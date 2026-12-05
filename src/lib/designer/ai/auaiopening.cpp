// AI assistance: filling the holes a removed door or window leaves in the walls.
//
// A jig cut leaves a rectangular hole in each wall it passed through, and linings (faces running along the way through)
// from one hole to the other, on one of the walls. A window's pane lies in the plane of one of the holes.
#include "auaiopening.h"
//
#include "auscface.h"
#include <QList>
#include <QVector>
#include <algorithm>
#include <cmath>

namespace
{
	const double c_Close = 0.02;	// Feet.
	const double c_Depth = 30;		// Feet; the furthest apart two walls joined by one opening may be.
	const double c_Beside = 0.05;	// Feet outside the hole at which the wall must be found.

	double At(const AuPoint& p, int axis)
	{
		return axis == 0 ? p.x : axis == 1 ? p.y : p.z;
	}

	void Set(AuPoint& p, int axis, double v)
	{
		(axis == 0 ? p.x : axis == 1 ? p.y : p.z) = v;
	}

	// An opening: the way through is axis 't'; the hole spans lo..hi on axes 'u' and 'v'; the part itself lies lo..hi on 't'.
	struct AuAiHole
	{
		int m_T, m_U, m_V;
		AuPoint m_Lo, m_Hi;
	};

	struct AuAiExtent
	{
		AuPoint m_Lo, m_Hi;
	};

	AuAiExtent Box(const AuScFace& face)
	{
		AuAiExtent e;
		for(int k=0; k<face.VertexCount(); k++)
		{
			const AuPoint p = face.Vertex(k);
			for(int a=0; a<3; a++)
			{
				if(!k || At(p, a) < At(e.m_Lo, a))
					Set(e.m_Lo, a, At(p, a));
				if(!k || At(p, a) > At(e.m_Hi, a))
					Set(e.m_Hi, a, At(p, a));
			}
		}
		return e;
	}

	bool Flat(const AuAiExtent& e, int axis)
	{
		return At(e.m_Hi, axis) - At(e.m_Lo, axis) < c_Close;
	}

	bool ReadHole(const AuScPart& part, AuAiHole& h, QString& error)
	{
		AuScFaceList faces;
		part.Faces(faces);
		if(faces.isEmpty())
		{
			error = "has no surfaces to show where its opening is; put the door in its closed state";
			return false;
		}
		faces.Extents(h.m_Lo, h.m_Hi);
		h.m_T = 0;
		for(int a=1; a<3; a++)
			if(At(h.m_Hi, a) - At(h.m_Lo, a) < At(h.m_Hi, h.m_T) - At(h.m_Lo, h.m_T))
				h.m_T = a;
		h.m_U = h.m_T == 0 ? 1 : 0;
		h.m_V = h.m_T == 2 ? 1 : 2;
		// A rectangle: every face square to an axis, with every corner at a corner of the box.
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuPoint n = (*fi)->FaceNormal();
			if(std::max(std::fabs(n.x), std::max(std::fabs(n.y), std::fabs(n.z))) < 0.999)
			{
				error = "is slanted; only openings square to the axes can be filled so far";
				return false;
			}
			for(int k=0; k<(*fi)->VertexCount(); k++)
			{
				const AuPoint p = (*fi)->Vertex(k);
				for(int a=0; a<3; a++)
					if(std::fabs(At(p, a) - At(h.m_Lo, a)) > c_Close && std::fabs(At(p, a) - At(h.m_Hi, a)) > c_Close)
					{
						error = "is not a plain rectangle square to the axes; only those openings can be filled so far";
						return false;
					}
			}
		}
		return true;
	}

	// A face running from one side of the opening to the other along an edge of the hole.
	bool IsLining(const AuScFace& face, const AuAiHole& h)
	{
		const AuAiExtent e = Box(face);
		if(At(e.m_Lo, h.m_T) < At(h.m_Lo, h.m_T) - c_Depth || At(e.m_Hi, h.m_T) > At(h.m_Hi, h.m_T) + c_Depth || Flat(e, h.m_T))
			return false;
		for(int side=0; side<2; side++)
		{
			const int across = side ? h.m_V : h.m_U, along = side ? h.m_U : h.m_V;
			if(Flat(e, across) && (std::fabs(At(e.m_Lo, across) - At(h.m_Lo, across)) < c_Close
					|| std::fabs(At(e.m_Lo, across) - At(h.m_Hi, across)) < c_Close)
					&& At(e.m_Lo, along) > At(h.m_Lo, along) - c_Close && At(e.m_Hi, along) < At(h.m_Hi, along) + c_Close)
				return true;
		}
		return false;
	}

	// True if the point (u, v) is strictly within the loop of 'n' corners of a face starting at corner 'first'.
	bool Within(const AuScFace& face, int first, int n, const AuAiHole& h, double u, double v)
	{
		int sign = 0;
		for(int k=0; k<n; k++)
		{
			const AuPoint a = face.Vertex(first + k), b = face.Vertex(first + (k+1)%n);
			const double du = At(b, h.m_U) - At(a, h.m_U), dv = At(b, h.m_V) - At(a, h.m_V);
			const double length = std::sqrt(du*du + dv*dv);
			if(length < 1e-6)
				continue;
			const double side = (du * (v - At(a, h.m_V)) - dv * (u - At(a, h.m_U))) / length;
			if(std::fabs(side) < 1e-4 || (sign && (side > 0) != (sign > 0)))
				return false;
			sign = side > 0 ? 1 : -1;
		}
		return sign != 0;
	}

	// True if the point (u, v) is strictly within a face lying square to 't'.
	bool Covers(const AuScFace& face, const AuAiHole& h, double u, double v)
	{
		const int n = face.VertexCount();
		if(n <= 4)
			return Within(face, 0, n, h, u, v);
		for(int first=0; first+2<n; first+=3)		// A polygon face lists the corners of its triangles.
			if(Within(face, first, 3, h, u, v))
				return true;
		return false;
	}

	// If the faces square to 't' at 'plane' surround an empty hole of this shape, returns the largest of those beside it.
	const AuScFace* Surround(const AuScFaceList& faces, const AuAiHole& h, double plane)
	{
		QList<const AuScFace*> level;
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuAiExtent e = Box(**fi);
			if(Flat(e, h.m_T) && std::fabs(At(e.m_Lo, h.m_T) - plane) < c_Close)
				level.append(*fi);
		}
		const double u0 = At(h.m_Lo, h.m_U), u1 = At(h.m_Hi, h.m_U), v0 = At(h.m_Lo, h.m_V), v1 = At(h.m_Hi, h.m_V);
		foreach(const AuScFace* face, level)		// Nothing may be in the hole already.
			for(int i=1; i<8; i++)
				for(int j=1; j<8; j++)
					if(Covers(*face, h, u0 + (u1 - u0) * (i - 0.013) / 8, v0 + (v1 - v0) * (j - 0.029) / 8))
						return 0;
		const double beside[4][2] = { {u0 - c_Beside, v0 + (v1 - v0) * 0.487}, {u1 + c_Beside, v0 + (v1 - v0) * 0.513},
				{u0 + (u1 - u0) * 0.487, v0 - c_Beside}, {u0 + (u1 - u0) * 0.513, v1 + c_Beside} };
		const AuScFace* best = 0;
		int sides = 0;
		for(int s=0; s<4; s++)
		{
			bool found = false;
			foreach(const AuScFace* face, level)
				if(Covers(*face, h, beside[s][0], beside[s][1]))
				{
					found = true;
					if(!best || face->Area() > best->Area())
						best = face;
				}
			if(found)
				sides++;
		}
		// At a bend in the wall, as where a canopy starts, one side of the hole may have nothing level with it.
		return sides >= 3 ? best : 0;
	}

	// True if a face square to 't' at 'plane' lies over the middle of the hole.
	bool Closed(const AuScFaceList& faces, const AuAiHole& h, double plane)
	{
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuAiExtent e = Box(**fi);
			if(Flat(e, h.m_T) && std::fabs(At(e.m_Lo, h.m_T) - plane) < c_Close
					&& Covers(**fi, h, (At(h.m_Lo, h.m_U) + At(h.m_Hi, h.m_U)) / 2 + 0.0013, (At(h.m_Lo, h.m_V) + At(h.m_Hi, h.m_V)) / 2 + 0.0029))
				return true;
		}
		return false;
	}

	// A face over the hole at 'plane', colored as 'model' and with its texture carried straight across.
	AuScFace* Patch(const AuScFace& model, const AuAiHole& h, double plane)
	{
		// Texture coordinates as a straight-line function of (u, v), from three corners of the model.
		const AuScPoint a = model.Vertex(0), b = model.Vertex(1), c = model.Vertex(2);
		const double bu = At(b, h.m_U) - At(a, h.m_U), bv = At(b, h.m_V) - At(a, h.m_V);
		const double cu = At(c, h.m_U) - At(a, h.m_U), cv = At(c, h.m_V) - At(a, h.m_V);
		const double det = bu * cv - bv * cu;
		const AuPoint normal = model.FaceNormal();
		const double u0 = At(h.m_Lo, h.m_U), u1 = At(h.m_Hi, h.m_U), v0 = At(h.m_Lo, h.m_V), v1 = At(h.m_Hi, h.m_V);
		QVector<AuScPoint> p;
		const double corner[4][2] = { {u0, v0}, {u0, v1}, {u1, v1}, {u1, v0} };
		for(int k=0; k<4; k++)
		{
			const double du = corner[k][0] - At(a, h.m_U), dv = corner[k][1] - At(a, h.m_V);
			const double s = std::fabs(det) > 1e-9 ? (du * cv - dv * cu) / det : 0;
			const double t = std::fabs(det) > 1e-9 ? (bu * dv - bv * du) / det : 0;
			AuPoint at(0, 0, 0);
			Set(at, h.m_T, plane);
			Set(at, h.m_U, corner[k][0]);
			Set(at, h.m_V, corner[k][1]);
			p.append(AuScPoint(at.x, at.y, at.z,
					float(a.TexCoord().x() + s * (b.TexCoord().x() - a.TexCoord().x()) + t * (c.TexCoord().x() - a.TexCoord().x())),
					float(a.TexCoord().y() + s * (b.TexCoord().y() - a.TexCoord().y()) + t * (c.TexCoord().y() - a.TexCoord().y())),
					normal));
		}
		AuScFace* face = new AuScFaceQuad(model, p[0], p[1], p[2], p[3]);
		const AuPoint made = face->FaceNormal();
		if(made.x * normal.x + made.y * normal.y + made.z * normal.z < 0)
		{
			delete face;
			face = new AuScFaceQuad(model, p[0], p[3], p[2], p[1]);
		}
		return face;
	}

	bool IsWall(const AuScPart& part)
	{
		return part.Type() == AuScPart::Part_Room || part.Type() == AuScPart::Part_Hull || part.Type() == AuScPart::Part_Mesh;
	}

	bool Overlaps(const AuAiExtent& e, const AuAiHole& h, double from, double to)
	{
		return At(e.m_Hi, h.m_T) > from - c_Close && At(e.m_Lo, h.m_T) < to + c_Close
				&& At(e.m_Hi, h.m_U) > At(h.m_Lo, h.m_U) + c_Close && At(e.m_Lo, h.m_U) < At(h.m_Hi, h.m_U) - c_Close
				&& At(e.m_Hi, h.m_V) > At(h.m_Lo, h.m_V) + c_Close && At(e.m_Lo, h.m_V) < At(h.m_Hi, h.m_V) - c_Close;
	}
}

bool AuAiOpening::LiesOn(const AuScPart& fitting, const AuScPart& wall)
{
	AuScFaceList mine, faces;
	fitting.Faces(mine);
	wall.Faces(faces);
	for(AuScFaceList::const_iterator mi = mine.cbegin(); mi != mine.cend(); ++mi)
		for(int k=0; k<(*mi)->VertexCount(); k++)
		{
			const AuPoint p = (*mi)->Vertex(k);
			for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
			{
				const AuPoint n = (*fi)->FaceNormal(), q = (*fi)->Vertex(0);
				const AuAiExtent e = Box(**fi);
				const double reach = 0.3;
				if(std::fabs((p.x - q.x) * n.x + (p.y - q.y) * n.y + (p.z - q.z) * n.z) < reach
						&& p.x > e.m_Lo.x - reach && p.x < e.m_Hi.x + reach && p.y > e.m_Lo.y - reach && p.y < e.m_Hi.y + reach
						&& p.z > e.m_Lo.z - reach && p.z < e.m_Hi.z + reach)
					return true;
			}
		}
	return false;
}

bool AuAiOpening::KeepsSupport(const AuScPart& fitting, const AuScPart& before, const AuScPart& after)
{
	AuScFaceList mine, old, made;
	fitting.Faces(mine);
	before.Faces(old);
	after.Faces(made);
	auto against = [](const AuScFace& face, const AuPoint& p, const AuPoint& facing)
	{
		const AuPoint n = face.FaceNormal(), q = face.Vertex(0);
		const AuAiExtent e = Box(face);
		const double reach = 0.3;
		return std::fabs(n.x * facing.x + n.y * facing.y + n.z * facing.z) > 0.95
				&& std::fabs((p.x - q.x) * n.x + (p.y - q.y) * n.y + (p.z - q.z) * n.z) < reach
				&& p.x > e.m_Lo.x - reach && p.x < e.m_Hi.x + reach && p.y > e.m_Lo.y - reach && p.y < e.m_Hi.y + reach
				&& p.z > e.m_Lo.z - reach && p.z < e.m_Hi.z + reach;
	};
	for(AuScFaceList::const_iterator mi = mine.cbegin(); mi != mine.cend(); ++mi)
		for(int k=0; k<(*mi)->VertexCount(); k++)
		{
			const AuPoint p = (*mi)->Vertex(k), facing = (*mi)->FaceNormal();
			for(AuScFaceList::const_iterator oi = old.cbegin(); oi != old.cend(); ++oi)
			{
				if(!against(**oi, p, facing))
					continue;
				const AuPoint n = (*oi)->FaceNormal(), q = (*oi)->Vertex(0);
				bool still = false;
				for(AuScFaceList::const_iterator ni = made.cbegin(); !still && ni != made.cend(); ++ni)
				{
					const AuPoint m = (*ni)->FaceNormal(), r = (*ni)->Vertex(0);
					still = m.x * n.x + m.y * n.y + m.z * n.z > 0.999
							&& std::fabs((r.x - q.x) * n.x + (r.y - q.y) * n.y + (r.z - q.z) * n.z) < 0.05
							&& against(**ni, p, facing);
				}
				if(!still)
					return false;
			}
		}
	return true;
}

bool AuAiOpening::Fill(quint16 id, const AuScParts& parts, const QSet<quint16>& removed, AuScParts& changed,
		QList<quint16>& walls, QString& error, int holes)
{
	const AuScPart* opening = parts.value(id);
	AuAiHole h;
	if(!ReadHole(*opening, h, error))
		return false;

	// How far the opening reaches along the way through: the part itself and the linings beside it.
	double from = At(h.m_Lo, h.m_T), to = At(h.m_Hi, h.m_T);
	QList<quint16> ids = parts.keys();
	std::sort(ids.begin(), ids.end());
	for(bool grew = true; grew;)
	{
		grew = false;
		foreach(quint16 wall, ids)
		{
			const AuScPart* part = changed.contains(wall) ? changed.value(wall) : parts.value(wall);
			if(removed.contains(wall) || !IsWall(*part))
				continue;
			AuScFaceList faces;
			part->Faces(faces);
			for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
			{
				const AuAiExtent e = Box(**fi);
				if(!IsLining(**fi, h) || At(e.m_Lo, h.m_T) > to + c_Close || At(e.m_Hi, h.m_T) < from - c_Close)
					continue;
				if(At(e.m_Lo, h.m_T) < from - c_Close || At(e.m_Hi, h.m_T) > to + c_Close)
					grew = true;
				from = std::min(from, At(e.m_Lo, h.m_T));
				to = std::max(to, At(e.m_Hi, h.m_T));
			}
		}
	}
	if(to - from > c_Depth)
	{
		error = "has linings running further than a doorway should";
		return false;
	}

	// Another opening sharing these linings would be left hanging.
	foreach(quint16 other, ids)
	{
		const AuScPart* part = parts.value(other);
		if(other == id || removed.contains(other) || (!part->IsDoor() && part->Type() != AuScPart::Part_Window))
			continue;
		AuScFaceList faces;
		part->Faces(faces);
		if(faces.isEmpty())
			continue;
		AuAiExtent e;
		faces.Extents(e.m_Lo, e.m_Hi);
		if(Overlaps(e, h, from, to))
		{
			error = QString("shares its opening with %1 (part %2); remove that as well").arg(part->TypeName()).arg(other);
			return false;
		}
	}

	int filled = 0;
	bool closed = false;
	foreach(quint16 wall, ids)
	{
		const AuScPart* part = changed.contains(wall) ? changed.value(wall) : parts.value(wall);
		if(removed.contains(wall) || !IsWall(*part))
			continue;
		AuScFaceList faces, kept;
		part->Faces(faces);
		QList<AuScFace*> patches;
		for(int end=0; end<2; end++)
		{
			const double plane = end ? to : from;
			if(end && to - from < c_Close)
				break;
			const AuScFace* model = Surround(faces, h, plane);
			if(model)
				patches.append(Patch(*model, h, plane));
		}
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuAiExtent e = Box(**fi);
			if(!IsLining(**fi, h) || At(e.m_Lo, h.m_T) < from - c_Close || At(e.m_Hi, h.m_T) > to + c_Close)
				kept.AddFace(**fi);
		}
		// Already closed, as when the pane of a pair between two rooms was removed just before.
		if(to - from < c_Close && patches.isEmpty() && changed.contains(wall) && Closed(faces, h, from))
			closed = true;
		if(patches.isEmpty())
			continue;		// Linings are only taken from a wall that has one of the holes.
		if(part->IsLocked() || part->IsHidden())
		{
			error = QString("is set in %1 (part %2), which is locked or hidden").arg(part->TypeName()).arg(wall);
			qDeleteAll(patches);
			return false;
		}
		filled += patches.size();
		foreach(AuScFace* patch, patches)
			kept.AddFace(*patch);
		qDeleteAll(patches);
		AuScPart* made = part->Clone();
		made->SetFaces(kept);
		delete changed.take(wall);
		changed.insert(wall, made);
		if(!walls.contains(wall))
			walls.append(wall);
	}
	if(to - from > c_Close ? filled < holes : !filled && !closed)
	{
		error = "has no hole in any wall that this can recognize; only rectangular openings in flat walls can be filled";
		return false;
	}
	return true;
}
