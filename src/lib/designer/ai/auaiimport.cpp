// AI assistance: reads a JSON file describing new parts.
//
// {"format":"openshores-ai-import", "version":1,
//  "parts":[{"type":"hull", "group":"optional",
//            "vertices":[[x,y,z], ...],
//            "faces":[{"v":[0,1,2,3], "texture":0}, ...]}]}
//
// Part types: "hull" and "roomVoid" are closed solids; their faces may be wound either way as long as they all agree.
// "mesh" is any set of faces, each wound counter-clockwise as seen from its visible side.
// "roomVoid" has artificial gravity with real +Z up unless it says otherwise: "gravity" is "artificial", "natural" or
// "zero", and "up" is a direction. Room voids are never textured.
// "walkPath" is {"type":"walkPath", "from":[x,y,z], "to":[x,y,z]}.
// "helm" is {"type":"helm", "at":[x,y,z], "look":[x,y,0]}: a seated helm station with its screen, facing "look"
// (default front). "at" is at walk path height, 1.64 ft above the floor. Preview starts the player at the helm.
// Coordinates are design coordinates in feet (+x left, +y front, +z up). Faces are flat, convex triangles or quads.
#include "auaiimport.h"
//
#include "auscface.h"
#include "auscparts.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QVector>
#include <cmath>

namespace
{
	const int MaxFileBytes = 4 * 1024 * 1024;
	const int MaxParts = 128;
	const int MaxVertices = 4000;
	const int MaxFaces = 4000;
	const int MaxVoidFaces = 64;
	const double MaxCoordinate = 2625;		// Half of the 1600 m design limit, in feet.
	const double MinEdge = 0.05;			// Feet.
	const double FlatTolerance = 0.01;		// Feet.
	const double TextureSize = 8;			// Feet per texture repeat.
	const float VoidOpacity = 0.25f;		// As on voids made in the designer.

	AuPoint Cross(const AuPoint& a, const AuPoint& b)
	{
		return AuPoint(a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x);
	}

	double Dot(const AuPoint& a, const AuPoint& b)
	{
		return double(a.x)*b.x + double(a.y)*b.y + double(a.z)*b.z;
	}

	AuPoint Sub(const AuPoint& a, const AuPoint& b)
	{
		return AuPoint(a.x - b.x, a.y - b.y, a.z - b.z);
	}

	double Length(const AuPoint& a)
	{
		return std::sqrt(Dot(a, a));
	}

	bool ReadPoint(const QJsonValue& value, AuPoint& out)
	{
		const QJsonArray a = value.toArray();
		if(a.size() != 3)
			return false;
		for(int k=0; k<3; k++)
			if(!a[k].isDouble() || !std::isfinite(a[k].toDouble()) || std::fabs(a[k].toDouble()) > MaxCoordinate)
				return false;
		out = AuPoint(a[0].toDouble(), a[1].toDouble(), a[2].toDouble());
		return true;
	}

	bool AddPart(AuScPart& part, const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		part.SetGroupName(obj.value("group").toString().left(64));
		if(parts.AddPart(part))
			return true;
		error = "was rejected by the designer";
		return false;
	}

	bool SetGravity(AuScRoomVoid& room, const QJsonObject& obj, QString& error)
	{
		GRAVITY gravity = G_Artificial;
		if(obj.contains("gravity"))
		{
			const QString name = obj.value("gravity").toString();
			if(name == "natural")
				gravity = G_Natural;
			else if(name == "zero")
				gravity = G_Zero;
			else if(name != "artificial")
			{
				error = "has unknown gravity; use artificial, natural or zero";
				return false;
			}
		}
		AuPoint up(0, 0, 1);
		if(obj.contains("up"))
		{
			if(!ReadPoint(obj.value("up"), up) || Length(up) < MinEdge)
			{
				error = "needs \"up\" to be a direction given as three numbers";
				return false;
			}
			const double len = Length(up);
			up = AuPoint(up.x / len, up.y / len, up.z / len);
		}
		room.SetGravity(gravity, up);
		return true;
	}

	bool ReadHelm(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at;
		if(!ReadPoint(obj.value("at"), at))
		{
			error = QString("needs \"at\", three numbers within +/-%1").arg(MaxCoordinate);
			return false;
		}
		AuPoint look(0, 1, 0);
		if(obj.contains("look") && (!ReadPoint(obj.value("look"), look) || std::fabs(look.z) > MinEdge
				|| Length(look) < MinEdge))
		{
			error = "needs \"look\" to be a level direction, such as [0,1,0]";
			return false;
		}
		const double len = Length(look);
		look = AuPoint(look.x / len, look.y / len, 0);

		// Screen size and placement measured from the helm of an existing, working ship.
		const double distance = 2.1, height = 2.25, halfWidth = 0.47, halfHeight = 0.235;
		const AuPoint up(0, 0, 1);
		const AuPoint across = Cross(up, AuPoint(-look.x, -look.y, 0));
		const AuPoint center(at.x + look.x * distance, at.y + look.y * distance, at.z + height);
		const AuPoint corner1(center.x - across.x * halfWidth, center.y - across.y * halfWidth, center.z - halfHeight);
		const AuPoint corner2(center.x + across.x * halfWidth, center.y + across.y * halfWidth, center.z + halfHeight);
		const AuMatrix4x4 screenPlane(center, across, up);

		AuScStationHelm helm;
		helm.MakeStation(AuScStation::Operator_Sit, at, at, corner1, corner2, screenPlane);
		return AddPart(helm, obj, parts, error);
	}

	bool ReadWalkPath(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint from, to;
		if(!ReadPoint(obj.value("from"), from) || !ReadPoint(obj.value("to"), to))
		{
			error = QString("needs \"from\" and \"to\", each three numbers within +/-%1").arg(MaxCoordinate);
			return false;
		}
		if(Length(Sub(from, to)) < MinEdge)
		{
			error = "is a walk path with both ends in the same place";
			return false;
		}
		AuScPathWalk path;
		path.MakePath(from, to);
		return AddPart(path, obj, parts, error);
	}

	struct Face
	{
		QVector<int> v;
		int texture;
	};

	bool ReadShape(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const QString type = obj.value("type").toString();
		const bool solid = type != "mesh";			// Hulls and voids must be closed.
		const int minElements = solid ? 4 : 1;
		const int maxFaces = type == "roomVoid" ? MaxVoidFaces : MaxFaces;

		const QJsonArray vertexArray = obj.value("vertices").toArray();
		const int minVertices = solid ? 4 : 3;
		if(vertexArray.size() < minVertices || vertexArray.size() > MaxVertices)
		{
			error = QString("needs %1 to %2 vertices").arg(minVertices).arg(MaxVertices);
			return false;
		}
		QVector<AuPoint> verts;
		for(int i=0; i<vertexArray.size(); i++)
		{
			AuPoint p;
			if(!ReadPoint(vertexArray[i], p))
			{
				error = QString("vertex %1 must be three numbers within +/-%2").arg(i).arg(MaxCoordinate);
				return false;
			}
			for(int j=0; j<verts.size(); j++)
				if(Length(Sub(p, verts[j])) < MinEdge)
				{
					error = QString("vertices %1 and %2 are in the same place").arg(j).arg(i);
					return false;
				}
			verts.append(p);
		}

		const QJsonArray faceArray = obj.value("faces").toArray();
		if(faceArray.size() < minElements || faceArray.size() > maxFaces)
		{
			error = QString("needs %1 to %2 faces").arg(minElements).arg(maxFaces);
			return false;
		}
		QVector<Face> faces;
		QVector<AuPoint> normals;
		QHash<quint64, int> edges;		// Directed edge -> face.
		QSet<int> used;
		double volume = 0;
		for(int i=0; i<faceArray.size(); i++)
		{
			const QJsonObject f = faceArray[i].toObject();
			const QJsonArray loop = f.value("v").toArray();
			const QString where = QString("face %1 ").arg(i);
			if(loop.size() != 3 && loop.size() != 4)
			{
				error = where + "must have 3 or 4 vertices";
				return false;
			}
			Face face;
			face.texture = f.value("texture").toInt(0);
			if(face.texture < 0 || face.texture > 14)
			{
				error = where + "has a texture slot outside 0 to 14";
				return false;
			}
			for(int k=0; k<loop.size(); k++)
			{
				const int index = loop[k].toInt(-1);
				if(index < 0 || index >= verts.size() || face.v.contains(index))
				{
					error = where + "has a bad or repeated vertex index";
					return false;
				}
				face.v.append(index);
				used.insert(index);
			}

			const int n = face.v.size();
			AuPoint normal(0, 0, 0);
			for(int k=1; k+1<n; k++)
			{
				const AuPoint c = Cross(Sub(verts[face.v[k]], verts[face.v[0]]), Sub(verts[face.v[k+1]], verts[face.v[0]]));
				normal = AuPoint(normal.x + c.x, normal.y + c.y, normal.z + c.z);
				volume += Dot(verts[face.v[0]], Cross(verts[face.v[k]], verts[face.v[k+1]])) / 6;
			}
			const double len = Length(normal);
			if(len < MinEdge * MinEdge)
			{
				error = where + "has no area";
				return false;
			}
			normal = AuPoint(normal.x / len, normal.y / len, normal.z / len);
			for(int k=0; k<n; k++)
			{
				const AuPoint& a = verts[face.v[k]];
				const AuPoint& b = verts[face.v[(k+1)%n]];
				const AuPoint& c = verts[face.v[(k+2)%n]];
				if(std::fabs(Dot(normal, Sub(a, verts[face.v[0]]))) > FlatTolerance)
				{
					error = where + "is not flat";
					return false;
				}
				if(Dot(normal, Cross(Sub(b, a), Sub(c, b))) <= 0)
				{
					error = where + "is not convex";
					return false;
				}
				const quint64 key = (quint64(face.v[k]) << 32) | quint64(face.v[(k+1)%n]);
				if(solid && edges.contains(key))
				{
					error = where + "disagrees with a neighbor's winding, or an edge is shared by more than two faces";
					return false;
				}
				edges.insert(key, i);
			}
			faces.append(face);
			normals.append(normal);
		}

		if(used.size() != verts.size())
		{
			error = "has vertices that no face uses";
			return false;
		}

		if(solid)
		{
			// Closed: every edge has its opposite. Single solid: all faces reachable across edges.
			QVector<QVector<int> > neighbors(faces.size());
			for(QHash<quint64, int>::const_iterator e = edges.constBegin(); e != edges.constEnd(); ++e)
			{
				const quint64 reverse = (e.key() << 32) | (e.key() >> 32);
				if(!edges.contains(reverse))
				{
					error = QString("is not closed: face %1 has an open edge").arg(e.value());
					return false;
				}
				neighbors[e.value()].append(edges.value(reverse));
			}
			QSet<int> reached;
			QVector<int> todo;
			todo.append(0);
			reached.insert(0);
			while(!todo.isEmpty())
			{
				const int f = todo.takeLast();
				foreach(int other, neighbors[f])
					if(!reached.contains(other))
					{
						reached.insert(other);
						todo.append(other);
					}
			}
			if(reached.size() != faces.size())
			{
				error = "is more than one separate solid; make each its own part";
				return false;
			}
			if(std::fabs(volume) < 1)
			{
				error = "encloses less than one cubic foot";
				return false;
			}
		}

		// The designer winds faces clockwise as seen from outside.
		const bool counterClockwise = !solid || volume > 0;
		AuScFaceList list;
		for(int i=0; i<faces.size(); i++)
		{
			const AuPoint n = counterClockwise ? normals[i] : AuPoint(-normals[i].x, -normals[i].y, -normals[i].z);
			QVector<AuScPoint> p;
			for(int k=0; k<faces[i].v.size(); k++)
			{
				const AuPoint& v = verts[faces[i].v[k]];
				p.append(AuScPoint(v.x, v.y, v.z, 0, 0, n));
			}
			if(counterClockwise)
				std::reverse(p.begin(), p.end());
			AuScFace* face = p.size() == 3
					? static_cast<AuScFace*>(new AuScFaceTri(p[0], p[1], p[2]))
					: static_cast<AuScFace*>(new AuScFaceQuad(p[0], p[1], p[2], p[3]));
			if(type == "roomVoid")
				face->SetOpacity(VoidOpacity);	// Players never see voids, so they get no texture.
			else
				face->TextureUnwrap(quint8(faces[i].texture), TextureSize, false, 0, AuMatrix4x4());
			list.AddFace(*face);
			delete face;
		}

		if(type == "hull")
		{
			AuScHull hull;
			hull.AddFaces(list);
			return AddPart(hull, obj, parts, error);
		}
		if(type == "roomVoid")
		{
			AuScRoomVoid room;
			room.AddFaces(list);
			if(!SetGravity(room, obj, error))
				return false;
			return AddPart(room, obj, parts, error);
		}
		AuScMesh mesh;
		mesh.AddFaces(list);
		return AddPart(mesh, obj, parts, error);
	}

	bool ReadPart(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const QString type = obj.value("type").toString();
		if(type == "walkPath")
			return ReadWalkPath(obj, parts, error);
		if(type == "helm")
			return ReadHelm(obj, parts, error);
		if(type == "hull" || type == "roomVoid" || type == "mesh")
			return ReadShape(obj, parts, error);
		error = "has an unknown type; use hull, roomVoid, mesh, walkPath or helm";
		return false;
	}
}

bool AuAiImport::FromJson(const QByteArray& json, AuScParts& parts, QString& error)
{
	if(json.size() > MaxFileBytes)
	{
		error = "The file is too large.";
		return false;
	}
	QJsonParseError parse;
	const QJsonDocument doc = QJsonDocument::fromJson(json, &parse);
	if(!doc.isObject())
	{
		error = "The file is not valid JSON: " + parse.errorString();
		return false;
	}
	const QJsonObject root = doc.object();
	if(root.value("format").toString() != "openshores-ai-import" || root.value("version").toInt() != 1)
	{
		error = "This is not a version 1 AI import file. (An exported design cannot be imported yet.)";
		return false;
	}
	const QJsonArray array = root.value("parts").toArray();
	if(array.isEmpty() || array.size() > MaxParts)
	{
		error = QString("The file needs 1 to %1 parts.").arg(MaxParts);
		return false;
	}
	for(int i=0; i<array.size(); i++)
	{
		QString why;
		if(!ReadPart(array[i].toObject(), parts, why))
		{
			error = QString("Part %1 %2.").arg(i).arg(why);
			return false;
		}
	}
	return true;
}
