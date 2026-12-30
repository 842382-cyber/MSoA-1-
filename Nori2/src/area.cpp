/*
    This file is part of Nori, a simple educational ray tracer

    Copyright (c) 2015 by Wenzel Jakob
	
	v1 - Dec 01 2020
	Copyright (c) 2020 by Adrian Jarabo

    Nori is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License Version 3
    as published by the Free Software Foundation.

    Nori is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

#include <nori/emitter.h>
#include <nori/warp.h>
#include <nori/mesh.h>
#include <nori/texture.h>
#include <cmath>

NORI_NAMESPACE_BEGIN

class AreaEmitter : public Emitter {
public:
	AreaEmitter(const PropertyList &props) {
		m_type = EmitterType::EMITTER_AREA;
		m_radiance = new ConstantSpectrumTexture(props.getColor("radiance", Color3f(1.f)));
		m_scale = props.getFloat("scale", 1.);
	}

	virtual std::string toString() const {
		return tfm::format(
			"AreaLight[\n"
			"  radiance = %s,\n"
			"  scale = %f,\n"
			"]",
			m_radiance->toString(), m_scale);
	}

	// We don't assume anything about the visibility of points specified in 'ref' and 'p' in the EmitterQueryRecord.
	virtual Color3f eval(const EmitterQueryRecord & lRec) const {
		if (!m_mesh)
			throw NoriException("There is no shape attached to this Area light!");

		// This function call can be done by bsdf sampling routines.
		// Hence the ray was already traced for us - i.e a visibility test was already performed.
		// Hence just check if the associated normal in emitter query record and incoming direction are not backfacing
		
		// Compute the cosine of the angle between the surface normal and the incoming direction
		float cosTheta = lRec.n.dot(-lRec.wi);
		// Check if the point is on the front side of the surface
		if (!(cosTheta > 0.f) || !std::isfinite(cosTheta)) {
			return Color3f(0.f);
		}

		// Evaluate the radiance of the emitter at the sampled point. 
		// Evaluation of the radiance is done with respect to the texture coordinates of the sampled point on the mesh.
		// Multiply by the scale factor to account for the intensity of the emitter.
		return m_radiance->eval(lRec.uv) * m_scale;
	}

	virtual Color3f sample(EmitterQueryRecord & lRec, const Point2f & sample, float optional_u) const {
		if (!m_mesh)
			throw NoriException("There is no shape attached to this Area light!");

		m_mesh->samplePosition(sample, lRec.p, lRec.n, lRec.uv);
		lRec.emitter = this;

		// Distance and direction from the reference point to the sampled point on the emitter
		Vector3f vec = lRec.p - lRec.ref;
		lRec.dist = vec.norm();
		if (!(lRec.dist > 0.f) || !std::isfinite(lRec.dist)) {
			lRec.wi = Vector3f(0.f);
			lRec.pdf = 0.f;
			return Color3f(0.f);
		}
		lRec.wi = vec / lRec.dist;

		// Compute the pdf with respect to solid angle
		lRec.pdf = pdf(lRec);
		if (!(lRec.pdf > 0.f) || !std::isfinite(lRec.pdf)) {
			lRec.pdf = 0.f;
			return Color3f(0.f);
		}

		// Return importance weight: radiance divided by solid angle pdf
		return eval(lRec) / lRec.pdf;
	}

	// Returns probability with respect to solid angle given by all the information inside the emitterqueryrecord.
	// Assumes all information about the intersection point is already provided inside.
	// WARNING: Use with care. Malformed EmitterQueryRecords can result in undefined behavior. 
	//			Plus no visibility is considered.
	virtual float pdf(const EmitterQueryRecord &lRec) const {
		if (!m_mesh)
			throw NoriException("There is no shape attached to this Area light!");

		Vector3f direction = lRec.p - lRec.ref;
		float distSquared = direction.squaredNorm();
		if (!(distSquared > 0.f) || !std::isfinite(distSquared))
			return 0.f;

		Vector3f wi = direction / std::sqrt(distSquared);
		float cosTheta = lRec.n.dot(-wi);
		// Check if the point is on the surface of the mesh
		if (!(cosTheta > 0.f) || !std::isfinite(cosTheta)) {
			return 0.f;
		}

		// Compute the pdf with respect to solid angle: pdf_solid = pdf_area * dist_squared / cosTheta
		float pdf_area = m_mesh->pdf(lRec.p);
		if (!(pdf_area > 0.f) || !std::isfinite(pdf_area))
			return 0.f;

		float pdf_solid = pdf_area * distSquared / cosTheta;
		return std::isfinite(pdf_solid) ? pdf_solid : 0.f;
	}


	// Get the parent mesh
	void setParent(NoriObject *parent)
	{
		auto type = parent->getClassType();
		if (type == EMesh)
			m_mesh = static_cast<Mesh*>(parent);
	}

	// Set children
	void addChild(NoriObject* obj, const std::string& name = "none") {
		switch (obj->getClassType()) {
		case ETexture:
			if (name == "radiance")
			{
				delete m_radiance;
				m_radiance = static_cast<Texture*>(obj);
			}
			else
				throw NoriException("AreaEmitter::addChild(<%s>,%s) is not supported!",
					classTypeName(obj->getClassType()), name);
			break;

		default:
			throw NoriException("AreaEmitter::addChild(<%s>) is not supported!",
				classTypeName(obj->getClassType()));
		}
	}
protected:
	Texture* m_radiance;
	float m_scale;
};

NORI_REGISTER_CLASS(AreaEmitter, "area")
NORI_NAMESPACE_END
