#include <nori/warp.h>
#include <nori/integrator.h>
#include <nori/scene.h>
#include <nori/emitter.h>
#include <nori/bsdf.h>
#include <cmath>

NORI_NAMESPACE_BEGIN

class PathTracingMIS: public Integrator {
public:
    PathTracingMIS(const PropertyList& props) {
        // No parameters this time
    }

    /// Balance heuristic for Multiple Importance Sampling
    static inline float balanceHeuristic(float fPdf, float gPdf) {
        float sum = fPdf + gPdf;
        if (!(sum > 0.0f) || !std::isfinite(sum))
            return 0.0f;
        return fPdf / sum;
    }

    Color3f Li(const Scene* scene, Sampler* sampler, const Ray3f& ray) const override {
        Color3f Lo(0.0f);
        Color3f throughput(1.0f);
        Ray3f currentRay = ray;
        Intersection its;
        if (!scene->rayIntersect(currentRay, its))
            return scene->getBackground(currentRay);

        bool isPrimaryRay = true;
        while (true) {
            if (its.mesh->isEmitter()) {
                if (isPrimaryRay) {
                    EmitterQueryRecord emitterRecord(its.mesh->getEmitter(), currentRay.o, its.p, its.shFrame.n, its.uv);
                    Lo += throughput * its.mesh->getEmitter()->eval(emitterRecord);
                }
                break;
            }

            const BSDF* bsdf = its.mesh->getBSDF();
            if (!bsdf)
                break;

            // Emiter Sampling Estrategy (EMS)
            if (!scene->getLights().empty()) {
                float pdflight = 0.0f;
                const Emitter* em = scene->sampleEmitter(sampler->next1D(), pdflight);
                if (pdflight > 0.0f && em) {
                    EmitterQueryRecord emitterRecord(its.p);
                    Color3f Le = em->sample(emitterRecord, sampler->next2D(), 0.0f);
                    if (emitterRecord.pdf > 0.0f && !Le.isZero()) {
                        float cosTheta = std::abs(its.shFrame.n.dot(emitterRecord.wi));
                        if (cosTheta > 0.0f) {
                            Ray3f shadowRay(its.p, emitterRecord.wi, Epsilon, emitterRecord.dist * (1.0f - 1e-4f));
                            if (!scene->rayIntersect(shadowRay)) {
                                BSDFQueryRecord bsdfRecord(its.toLocal(-currentRay.d), its.toLocal(emitterRecord.wi), its.uv, ESolidAngle);
                                Color3f f = bsdf->eval(bsdfRecord);
                                if (!f.isZero()) {
                                    float w_ems = 1.0f;
                                    if (!em->isDelta()) {
                                        float pdf_ems = pdflight * emitterRecord.pdf;
                                        float pdf_mats = bsdf->pdf(bsdfRecord);
                                        w_ems = balanceHeuristic(pdf_ems, pdf_mats);
                                    }
                                    Lo += throughput * w_ems
                                        * (Le * cosTheta * f) / pdflight;
                                }
                            }
                        }
                    }
                }
            }

            // Material Sampling Strategy (MATS) + Indirect illumination
            BSDFQueryRecord bRec(its.toLocal(-currentRay.d), its.uv);
            Color3f weight = bsdf->sample(bRec, sampler->next2D());
            if (weight.isZero())
                break;

            Vector3f wo = its.toWorld(bRec.wo);
            Ray3f bsdfRay(its.p, wo);

            // Direct contribution from MATS
            Intersection nextIts;
            bool hitSomething = scene->rayIntersect(bsdfRay, nextIts);

            if (hitSomething && nextIts.mesh->isEmitter()) {
                EmitterQueryRecord emitterRecord(nextIts.mesh->getEmitter(), its.p, nextIts.p, nextIts.shFrame.n, nextIts.uv);
                Color3f Le = nextIts.mesh->getEmitter()->eval(emitterRecord);
                if (!Le.isZero()) {
                    float w_mats = 1.0f;
                    if (bRec.measure != EDiscrete) {
                        float pdf_mats = bsdf->pdf(bRec);
                        float pdflight_mats = scene->pdfEmitter(nextIts.mesh->getEmitter());
                        float pdf_ems = pdflight_mats * nextIts.mesh->getEmitter()->pdf(emitterRecord);
                        w_mats = balanceHeuristic(pdf_mats, pdf_ems);
                    }
                    Lo += throughput * w_mats * Le * weight;
                }
                // Emitter surfaces do not bounce further
                break;
            }
            // Environment background
            if (!hitSomething) {
                float pdf_env = 0.0f;
                Color3f Le = scene->getBackground(bsdfRay, pdf_env);
                if (!Le.isZero()) {
                    float w_mats = 1.0f;
                    if (bRec.measure != EDiscrete && scene->getEnvironmentalEmitter()) {
                        float pdf_mats = bsdf->pdf(bRec);
                        float pdflight_env = scene->pdfEmitter(scene->getEnvironmentalEmitter());
                        float pdf_ems = pdflight_env * pdf_env;
                        w_mats = balanceHeuristic(pdf_mats, pdf_ems);
                    }
                    Lo += throughput * w_mats * Le * weight;
                }
                break; // Ray escaped, no further bounces
            }

            Color3f nextThroughput = throughput * weight;
            
            // Russian Roulette
            float pSurvive = std::min(nextThroughput.maxCoeff(), 0.95f);
            if (!(pSurvive > 0.f) || sampler->next1D() >= pSurvive)
                break;

            throughput = nextThroughput / pSurvive;
            currentRay.o = bsdfRay.o;
            currentRay.d = bsdfRay.d;
            currentRay.mint = bsdfRay.mint;
            currentRay.maxt = bsdfRay.maxt;
            currentRay.update();
            its = nextIts;
            isPrimaryRay = false;
        }

        return Lo;
    }

    std::string toString() const {
        return "Path Tracing MIS []";
    }
};

NORI_REGISTER_CLASS(PathTracingMIS, "path_mis");
NORI_NAMESPACE_END