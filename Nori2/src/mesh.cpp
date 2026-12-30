/*
    This file is part of Nori, a simple educational ray tracer

    Copyright (c) 2015 by Wenzel Jakob

    v1 - Dec 2020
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


#include <nori/mesh.h>
#include <nori/bbox.h>
#include <nori/bsdf.h>
#include <nori/emitter.h>
#include <nori/warp.h>
#include <Eigen/Geometry>

NORI_NAMESPACE_BEGIN

Mesh::Mesh() { }

Mesh::~Mesh() {
    m_pdf.clear();
    delete m_bsdf;
    delete m_emitter;
}

void Mesh::activate() {
    if (!m_bsdf) {
        /* If no material was assigned, instantiate a diffuse BRDF */
        m_bsdf = static_cast<BSDF *>(
            NoriObjectFactory::createInstance("diffuse", PropertyList()));
    }

    /* Discrete probability distribution over triangles.
       Each triangle is weighted by its surface area so that larger triangles are selected more often. */

    m_pdf.clear();
    for (uint32_t i = 0; i < m_F.cols(); ++i)
        m_pdf.append(surfaceArea(i));

    m_pdf.normalize(); /* Normalize the weights to obtain probabilities */
}

float Mesh::surfaceArea(n_UINT index) const {
    n_UINT i0 = m_F(0, index), i1 = m_F(1, index), i2 = m_F(2, index);

    const Point3f p0 = m_V.col(i0), p1 = m_V.col(i1), p2 = m_V.col(i2);

    return 0.5f * Vector3f((p1 - p0).cross(p2 - p0)).norm();
}

bool Mesh::rayIntersect(n_UINT index, const Ray3f &ray, float &u, float &v, float &t) const {
    n_UINT i0 = m_F(0, index), i1 = m_F(1, index), i2 = m_F(2, index);
    const Point3f p0 = m_V.col(i0), p1 = m_V.col(i1), p2 = m_V.col(i2);

    /* Find vectors for two edges sharing v[0] */
    Vector3f edge1 = p1 - p0, edge2 = p2 - p0;

    /* Begin calculating determinant - also used to calculate U parameter */
    Vector3f pvec = ray.d.cross(edge2);

    /* If determinant is near zero, ray lies in plane of triangle */
    float det = edge1.dot(pvec);

    if (det > -1e-8f && det < 1e-8f)
        return false;
    float inv_det = 1.0f / det;

    /* Calculate distance from v[0] to ray origin */
    Vector3f tvec = ray.o - p0;

    /* Calculate U parameter and test bounds */
    u = tvec.dot(pvec) * inv_det;
    if (u < 0.0 || u > 1.0)
        return false;

    /* Prepare to test V parameter */
    Vector3f qvec = tvec.cross(edge1);

    /* Calculate V parameter and test bounds */
    v = ray.d.dot(qvec) * inv_det;
    if (v < 0.0 || u + v > 1.0)
        return false;

    /* Ray intersects triangle -> compute t */
    t = edge2.dot(qvec) * inv_det;

    return t >= ray.mint && t <= ray.maxt;
}

BoundingBox3f Mesh::getBoundingBox(n_UINT index) const {
    BoundingBox3f result(m_V.col(m_F(0, index)));
    result.expandBy(m_V.col(m_F(1, index)));
    result.expandBy(m_V.col(m_F(2, index)));
    return result;
}

Point3f Mesh::getCentroid(n_UINT index) const {
    return (1.0f / 3.0f) *
        (m_V.col(m_F(0, index)) +
         m_V.col(m_F(1, index)) +
         m_V.col(m_F(2, index)));
}

/**
 * \brief Uniformly sample a position on the mesh with
 * respect to surface area. Returns both position and normal
 */
void Mesh::samplePosition(const Point2f &sample, Point3f &p, Normal3f &n, Point2f &uv) const
{
    // Aux variable to store the sample, since sampleReuse() will modify it and original sample is const
    Point2f sample_aux = sample;
    
    // Select a random triangle based on the discrete pdf of triangle areas
    uint32_t idx = m_pdf.sampleReuse(sample_aux.x());
    // Index of the triangle's vertices
    uint32_t idx0 = m_F(0, idx);
    uint32_t idx1 = m_F(1, idx);
    uint32_t idx2 = m_F(2, idx);

    // Points of the triangle's vertices
    Point3f p0 = m_V.col(idx0);
    Point3f p1 = m_V.col(idx1);
    Point3f p2 = m_V.col(idx2);

    Point2f barycentric = Warp::squareToUniformTriangle(sample_aux);

    // Barycentric coordinates for the sampled point
    float u = barycentric.x();
    float v = barycentric.y();
    float w = 1.f - u - v;

    // Compute the sampled 3d point on the triangle using barycentric coordinates
    p = p0*w + p1*u + p2*v;

    // Interpolate the normal
    if (m_N.cols() > 0) {
        Normal3f n0 = m_N.col(idx0);
        Normal3f n1 = m_N.col(idx1);
        Normal3f n2 = m_N.col(idx2);
        Normal3f interpolatedNormal = n0*w + n1*u + n2*v;
        if (interpolatedNormal.squaredNorm() > 0.f) {
            n = interpolatedNormal.normalized();
        } else {
            n = Normal3f((p1-p0).cross(p2-p0).normalized());
        }
    } else { // Geometry normal if no vertex normals are provided
        n = Normal3f(
            (p1-p0).cross(p2-p0).normalized()
        );
    }

    // Interpolate the texture coordinates
    if (m_UV.cols() > 0) {
        Point2f uv0 = m_UV.col(idx0);
        Point2f uv1 = m_UV.col(idx1);
        Point2f uv2 = m_UV.col(idx2);
        uv = uv0*w + uv1*u + uv2*v;
    } else {
        uv = Point2f(0.f); // Default UV coordinates if none are provided
    }
}

/// Return the surface area of the given triangle
float Mesh::pdf(const Point3f &p) const
{
    // Uniform distribution over the surface of the mesh: pdf = 1 / totalArea
    return m_pdf.getNormalization();
}


void Mesh::addChild(NoriObject *obj, const std::string& name) {
    switch (obj->getClassType()) {
        case EBSDF:
            if (m_bsdf)
                throw NoriException(
                    "Mesh: tried to register multiple BSDF instances!");
            m_bsdf = static_cast<BSDF *>(obj);
            break;

        case EEmitter: {
                Emitter *emitter = static_cast<Emitter *>(obj);
                if (m_emitter)
                    throw NoriException(
                        "Mesh: tried to register multiple Emitter instances!");
                m_emitter = emitter;
            }
            break;

        default:
            throw NoriException("Mesh::addChild(<%s>) is not supported!",
                                classTypeName(obj->getClassType()));
    }
}

std::string Mesh::toString() const {
    return tfm::format(
        "Mesh[\n"
        "  name = \"%s\",\n"
        "  vertexCount = %i,\n"
        "  triangleCount = %i,\n"
        "  bsdf = %s,\n"
        "  emitter = %s\n"
        "]",
        m_name,
        m_V.cols(),
        m_F.cols(),
        m_bsdf ? indent(m_bsdf->toString()) : std::string("null"),
        m_emitter ? indent(m_emitter->toString()) : std::string("null")
    );
}

std::string Intersection::toString() const {
    if (!mesh)
        return "Intersection[invalid]";

    return tfm::format(
        "Intersection[\n"
        "  p = %s,\n"
        "  t = %f,\n"
        "  uv = %s,\n"
        "  shFrame = %s,\n"
        "  geoFrame = %s,\n"
        "  mesh = %s\n"
        "]",
        p.toString(),
        t,
        uv.toString(),
        indent(shFrame.toString()),
        indent(geoFrame.toString()),
        mesh ? mesh->toString() : std::string("null")
    );
}

NORI_NAMESPACE_END