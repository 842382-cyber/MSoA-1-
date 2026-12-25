#include <nori/warp.h>
#include <nori/integrator.h>
#include <nori/scene.h>
#include <nori/camera.h>
#include <nori/emitter.h>
#include <nori/bsdf.h>
#include <nori/transient.h>

#include <filesystem>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <cmath>

NORI_NAMESPACE_BEGIN

const double TOF = 299792458.0;
const double AIR_IOR = 1.000277;

class PathTracingMISTransient: public Integrator {
public:
    PathTracingMISTransient(const PropertyList& props)
        : m_numFrames(props.getInteger("numFrames")),
          m_tStart(props.getFloat("tStart")),
          m_tEnd(props.getFloat("tEnd")),
          m_sigma(props.getFloat(
              "sigma", static_cast<float>((m_tEnd - m_tStart) / m_numFrames))) { }

    void preprocess(const Scene *scene) override {
        const Vector2i &outputSize = scene->getCamera()->getOutputSize();
        m_transient = std::make_unique<Transient>(
            outputSize.x(), outputSize.y(), m_numFrames,
            m_tStart, m_tEnd,
            scene->getSampler()->getSampleCount(), m_sigma);
    }

    void postprocess(const std::string &outputName) override {
        if (!m_transient)
            throw std::logic_error("Transient integrator was not preprocessed");

        const std::filesystem::path basePath(outputName);
        const std::filesystem::path outputDirectory =
            basePath.parent_path() /
            (basePath.filename().string() + "_transient");
        std::filesystem::create_directories(outputDirectory);

        for (std::size_t frameIndex = 0;
             frameIndex < m_transient->frames.size(); ++frameIndex) {
            std::ostringstream frameName;
            frameName << "frame_" << std::setw(3) << std::setfill('0')
                      << frameIndex;
            const std::string framePath =
                (outputDirectory / frameName.str()).string();
            m_transient->frames[frameIndex].saveEXR(framePath);
            m_transient->frames[frameIndex].savePNG(framePath);
        }
    }

    /// Balance heuristic for Multiple Importance Sampling
    static inline float balanceHeuristic(float fPdf, float gPdf) {
        float sum = fPdf + gPdf;
        if (sum <= 0.0f)
            return 0.0f;
        return fPdf / sum;
    }

    Color3f Li(const Scene* scene, Sampler* sampler, const Ray3f& ray) const override {
        return Li(scene, sampler, ray, -1, -1);
    }

    Color3f Li(const Scene *scene, Sampler *sampler, const Ray3f &ray,
               int pixelX, int pixelY) const override {
        Intersection its;
        if (!scene->rayIntersect(ray, its))
            return scene->getBackground(ray);
        const double time = its.t * AIR_IOR / TOF;
        return Li(scene, sampler, ray, its, true, time, AIR_IOR,
                  Color3f(1.0f), pixelX, pixelY);
    }

    Color3f Li(const Scene *scene, Sampler *sampler, const Ray3f &ray,
               const Intersection &its, bool isPrimaryRay, double time,
               double currentIOR, const Color3f &throughput,
               int pixelX, int pixelY) const {
        Color3f Lo(0.0f);

        if (its.mesh->isEmitter()){
            if(isPrimaryRay){
                // If the intersection point is on an emitter, add its emitted radiance
                EmitterQueryRecord emitterRecord(its.mesh->getEmitter(), ray.o, its.p, its.shFrame.n, its.uv);
                Color3f Le = its.mesh->getEmitter()->eval(emitterRecord);
                Lo += Le;
                if (pixelX >= 0 && pixelY >= 0)
                    m_transient->addSample(pixelX, pixelY, time, throughput * Le);
            } 
            return Lo; 
        }

        const BSDF* bsdf = its.mesh->getBSDF();
        if (!bsdf)
            return Lo;

        if (!scene->getLights().empty()){
            //Emitter Sampling Strategy (EMS)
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
                                float w_ems = 1.0f;
                                if (!em->isDelta()) {
                                    float pdf_ems = pdflight * emitterRecord.pdf;
                                    float pdf_mats = bsdf->pdf(bsdfRecord);
                                    w_ems = balanceHeuristic(pdf_ems, pdf_mats);
                                }
                                Color3f contribution =
                                    w_ems * (Le * cosTheta * f) / pdflight;
                                Lo += contribution;
                                if (pixelX >= 0 && pixelY >= 0 &&
                                    std::isfinite(emitterRecord.dist)) {
                                    m_transient->addSample(
                                        pixelX, pixelY,
                                        time + emitterRecord.dist * currentIOR / TOF,
                                        throughput * contribution);
                                }
                            }
                        }
                    }
                }
            }
        }

        // Material Sampling Strategy (MATS) + Indirect illumination
        BSDFQueryRecord bRec(its.toLocal(-ray.d), its.uv);
        Color3f weight = bsdf->sample(bRec, sampler->next2D());
        if (!weight.isZero()) {
            const double nextIOR = currentIOR * bRec.eta;
            Vector3f wo = its.toWorld(bRec.wo);
            Ray3f bsdfRay(its.p, wo);

            // Direct contribution from MATS
            Intersection its_light;
            bool hitSomething = scene->rayIntersect(bsdfRay, its_light);

            if (hitSomething && its_light.mesh->isEmitter()) {
                EmitterQueryRecord emitterRecord(its_light.mesh->getEmitter(), its.p, its_light.p, its_light.shFrame.n, its_light.uv);
                Color3f Le = its_light.mesh->getEmitter()->eval(emitterRecord);
                if (!Le.isZero()) {
                    float w_mats = 1.0f;
                    if (bRec.measure != EDiscrete) {
                        float pdf_mats = bsdf->pdf(bRec);
                        float pdflight_mats = scene->pdfEmitter(its_light.mesh->getEmitter());
                        float pdf_ems = pdflight_mats * its_light.mesh->getEmitter()->pdf(emitterRecord);
                        
                        w_mats = balanceHeuristic(pdf_mats, pdf_ems);
                    }
                    Color3f contribution = w_mats * Le * weight;
                    Lo += contribution;
                    if (pixelX >= 0 && pixelY >= 0)
                        m_transient->addSample(
                            pixelX, pixelY,
                            time + its_light.t * nextIOR / TOF,
                            throughput * contribution);
                }
                return Lo; // Emitter surfaces do not bounce further
            } else if (!hitSomething) {
                // Environment background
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
                    Lo += w_mats * Le * weight;
                }
                return Lo; // Ray escaped, no further bounces
            }

            // Russian Roulette
            float pSurvive = std::min(weight.maxCoeff(), 0.95f);
            if(sampler->next1D() >= pSurvive){
                return Lo;
            }
            weight /= pSurvive;   

            return Lo + weight * Li(
                scene, sampler, bsdfRay, its_light, false,
                time + its_light.t * nextIOR / TOF, nextIOR,
                throughput * weight, pixelX, pixelY);
        }

        return Lo;
    }

    std::string toString() const {
        return "Path Tracing MIS Transient []";
    }

private:
    int m_numFrames;
    double m_tStart, m_tEnd, m_sigma;
    std::unique_ptr<Transient> m_transient;
};

NORI_REGISTER_CLASS(PathTracingMISTransient, "path_mis_transient");
NORI_NAMESPACE_END
