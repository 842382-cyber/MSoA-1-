#include <nori/warp.h>
#include <nori/integrator.h>
#include <nori/scene.h>
#include <nori/emitter.h>
#include <nori/bsdf.h>

NORI_NAMESPACE_BEGIN

class PathTracingNEE: public Integrator {
public:
    PathTracingNEE(const PropertyList& props) {
        // No parameters this time
    }

    Color3f Li(const Scene* scene, Sampler* sampler, const Ray3f& ray) const override {
        return Li(scene, sampler, ray, true);
    }

    Color3f Li(const Scene* scene, Sampler* sampler, const Ray3f& ray, bool isDelta) const {
        Color3f Lo(0.0f);

        // Find the surface that is visible in the requested direction
        Intersection its;
        if (!scene->rayIntersect(ray, its)) {
            if (isDelta)
                return scene->getBackground(ray);
            return Lo;
        }

        // If the intersection point is on an emitter:
        // only add its emitted radiance if it's the primary ray or previous bounce was specular (delta)
        if (its.mesh->isEmitter()) {
            if (isDelta) {
                EmitterQueryRecord emitterRecord(its.mesh->getEmitter(), ray.o, its.p, its.shFrame.n, its.uv);
                Lo += its.mesh->getEmitter()->eval(emitterRecord);
            }
            return Lo;
        }

        const BSDF* bsdf = its.mesh->getBSDF();
        if (!bsdf) {
            return Lo;
        }

        // Next Event Estimation
        if (!scene->getLights().empty()) {
            float pdflight = 0.0f;
            const Emitter* em = scene->sampleEmitter(sampler->next1D(), pdflight);
            if (pdflight > 0.0f && em) {
                EmitterQueryRecord emitterRecord(its.p);
                Color3f Le = em->sample(emitterRecord, sampler->next2D(), 0.0f);
                if (emitterRecord.pdf > 0.0f && !Le.isZero()) {
                    float cosTheta = its.shFrame.n.dot(emitterRecord.wi);
                    if (cosTheta > 0.0f) {
                        Ray3f shadowRay(its.p, emitterRecord.wi, Epsilon, emitterRecord.dist * (1.0f - 1e-4f));
                        if (!scene->rayIntersect(shadowRay)) {
                            BSDFQueryRecord bsdfRecord(its.toLocal(-ray.d), its.toLocal(emitterRecord.wi), its.uv, ESolidAngle);
                            Color3f f = bsdf->eval(bsdfRecord);
                            if (!f.isZero()) {
                                Lo += (Le * cosTheta * f) / pdflight;
                            }
                        }
                    }
                }
            }
        }

        // BSDF Sampling (Indirect illumination)
        BSDFQueryRecord bRec(its.toLocal(-ray.d), its.uv);
        Color3f weight = bsdf->sample(bRec, sampler->next2D());

        if (weight.isZero()) {
            return Lo;
        }

        // Russian Roulette
        float pSurvive = std::min(weight.maxCoeff(), 0.95f);
        if (sampler->next1D() < pSurvive) {
            weight /= pSurvive;
        } else {
            return Lo;
        }

        Vector3f wo = its.toWorld(bRec.wo);
        Ray3f bsdfRay(its.p, wo);

        bool nextIsDelta = (bRec.measure == EDiscrete);

        return Lo + weight * Li(scene, sampler, bsdfRay, nextIsDelta);
    }

    std::string toString() const override {
        return "Path Tracing NEE []";
    }
};

NORI_REGISTER_CLASS(PathTracingNEE, "path_nee");
NORI_NAMESPACE_END