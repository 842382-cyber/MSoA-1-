#include <nori/warp.h>
#include <nori/integrator.h>
#include <nori/scene.h>
#include <nori/emitter.h>
#include <nori/bsdf.h>

NORI_NAMESPACE_BEGIN

class PathTracing: public Integrator {
public:
    PathTracingNEE(const PropertyList& props) {
        // No parameters this time
    }

    Color3f Li(const Scene* scene, Sampler* sampler, const Ray3f& ray) const {
        return Li(scene, sampler,ray,0,true);
    }

    Color3f Li(const Scene* scene, Sampler* sampler, const Ray3f& ray,int bounces, bool Delta) const {
        Color3f Lo(0.);
        
        // Find the surface that is visible in the requested direction
        Intersection its;

        if (!scene->rayIntersect(ray, its))
            return scene->getBackground(ray);

        
        if (its.mesh->isEmitter()){
            if (Delta){
                // If the intersection point is on an emitter, add its emitted radiance
                EmitterQueryRecord emitterRecord(its.mesh->getEmitter(), ray.o, its.p, its.shFrame.n, its.uv);
                Lo += its.mesh->getEmitter()->eval(emitterRecord);
            }

        }

        

        const BSDF* bsdf = its.mesh->getBSDF();
        if(!bsdf){
            return Lo;
        }

        if (scene->getLights().empty()){
            
            float pdflight;
            // Sample one of the lights in the scene randomly and get its pdf
            const Emitter* em = scene->sampleEmitter(sampler->next1D(), pdflight);
           
            if(pdflight > 0.f){
                EmitterQueryRecord emitterRecord(its.p);

                // Here we sample the light source, getting its importance weight (Le / pdf)
                // and direction.
                Color3f Le = em->sample(emitterRecord, sampler->next2D(), 0.);
                if(emitterRecord.pdf > 0.f && !Le.isZero()){
                    
                }
            }

        }

        BSDFQueryRecord bRec(its.toLocal(-ray.d), its.uv);
        Color3f weight = bsdf->sample(bRec, sampler->next2D());

        if (weight.isZero()) {
            return Lo;
        }

        Vector3f wo = its.toWorld(bRec.wo);
            
        Ray3f bsdfRay(its.p, wo);

        // Ruleta Rusa solo a partir del rebote 3 para no meter ruido en los primeros rebotes
        if (bounces >= 3) {
            float pSurvive = std::min(weight.maxCoeff(), 0.95f);
            if (sampler-> next1D() > pSurvive)
                return Lo;
            weight /= pSurvive;
        }

//        float pSurvive = std::min(weight.maxCoeff(), 0.80f);
//        if (sampler->next1D() > pSurvive) {
//            return Lo; // El camino es absorbido
//        }
//        weight /= pSurvive; // Re-escalado para mantener el estimador insesgado

        bounces=bounces+1;
        return weight* Li( scene, sampler, bsdfRay);

//        Intersection its_light;
//        if (scene->rayIntersect(bsdfRay, its_light)) {
//            if (its_light.mesh->isEmitter()){
//                EmitterQueryRecord emitterRecord(its_light.mesh->getEmitter(), its.p, its_light.p, its_light.shFrame.n, its_light.uv);
//                Color3f Le = its_light.mesh->getEmitter()->eval(emitterRecord);
//
//                // bsdf->sample() returns (fr * cos(theta)) / pdf
//                Lo += Le * weight;
//            }
//        } else {
//            Lo += scene->getBackground(bsdfRay) * weight;
//        }
//        
//        return Lo;
    }

    std::string toString() const {
        return "Path Tracing NEE []";
    }
};

NORI_REGISTER_CLASS(PathTracingNEE, "path_nee");
NORI_NAMESPACE_END