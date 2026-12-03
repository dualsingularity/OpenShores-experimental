// AI assistance: writes a readable (JSON) description of a spacecraft design.
#include "auaiexport.h"
//
#include "auscdesign.h"
#include "auscface.h"
#include "auscparts.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
	QJsonArray Vec(double x, double y, double z)
	{
		QJsonArray a;
		a << x << y << z;
		return a;
	}

	// Faces share a per-part vertex list, so adjoining faces can be recognized.
	void AddGeometry(QJsonObject& out, const AuScFaceList& faces)
	{
		QJsonArray vertices;
		QJsonArray faceArray;
		QHash<QByteArray, int> index;
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuScFace* face = *fi;
			QJsonArray loop;
			for(int i=0; i<face->VertexCount(); i++)
			{
				const AuScPoint v = face->Vertex(i);
				const QByteArray key = QByteArray::number(v.x, 'f', 4) + ',' + QByteArray::number(v.y, 'f', 4) + ','
						+ QByteArray::number(v.z, 'f', 4);
				QHash<QByteArray, int>::const_iterator known = index.constFind(key);
				if(known == index.constEnd())
				{
					known = index.insert(key, vertices.size());
					vertices.append(Vec(v.x, v.y, v.z));
				}
				loop.append(known.value());
			}
			QJsonObject f;
			f["v"] = loop;
			f["texture"] = int(face->TextureIndex());
			if(face->IsPainted())
				f["paint"] = face->Paint().name(QColor::HexArgb);
			if(face->Opacity() != 1)
				f["opacity"] = face->Opacity();
			if(face->SelfIllumination() != 0)
				f["selfIllumination"] = face->SelfIllumination();
			faceArray.append(f);
		}
		out["vertices"] = vertices;
		out["faces"] = faceArray;
	}
}

QByteArray AuAiExport::ToJson(const AuScDesign& design, const AuId& viewerId)
{
	QJsonObject root;
	root["format"] = "openshores-ai-export";
	root["version"] = 1;
	root["units"] = "design units (feet)";
	root["axes"] = "+x left, +y front, +z up";
	root["name"] = design.Name();
	root["state"] = int(design.State());

	QJsonObject volumes;
	volumes["hull"] = double(design.HullVolume());
	volumes["armor"] = double(design.ArmorVolume());
	volumes["bay"] = double(design.BayVolume());
	volumes["capacitor"] = double(design.CapacitorVolume());
	volumes["cryoBerth"] = double(design.CryoBerthVolume());
	volumes["ftlDrive"] = double(design.FTLDriveVolume());
	volumes["fuel"] = double(design.FuelVolume());
	volumes["hold"] = double(design.HoldVolume());
	volumes["lifeSupport"] = double(design.LifeSupportVolume());
	volumes["maneuverDrive"] = double(design.ManeuverDriveVolume());
	volumes["powerPlant"] = double(design.PowerPlantVolume());
	volumes["sensor"] = double(design.SensorVolume());
	volumes["shield"] = double(design.ShieldVolume());
	volumes["skeleton"] = double(design.SkeletonVolume());
	root["volumes"] = volumes;

	QJsonArray parts;
	const AuScParts& all = design.Parts();
	QList<quint16> ids = all.keys();
	std::sort(ids.begin(), ids.end());
	for(QList<quint16>::const_iterator ii = ids.cbegin(); ii != ids.cend(); ++ii)
	{
		const AuScPart* part = all.value(*ii);
		QJsonObject p;
		p["id"] = int(*ii);
		if(part->IsSealed() && !part->ArchId().IsNull() && part->ArchId() != viewerId)
		{
			p["sealed"] = true;
			parts.append(p);
			continue;
		}
		p["type"] = part->TypeName();
		p["typeId"] = int(part->Type());
		p["name"] = part->PartName();
		p["group"] = part->GroupName();
		p["omitted"] = part->IsOmitted();
		if(part->AssociatedPartId())
		{
			p["associatedPart"] = int(part->AssociatedPartId());
			p["associatedState"] = int(part->AssociatedPartState());
		}
		AuPoint min, max;
		if(part->ModelExtents(min, max))
		{
			p["min"] = Vec(min.x, min.y, min.z);
			p["max"] = Vec(max.x, max.y, max.z);
		}
		if(part->Type() == AuScPart::Part_RoomVoid)
		{
			const GRAVITY g = part->GravityType();
			p["gravity"] = g == G_Artificial ? "artificial" : g == G_Zero ? "zero" : "natural";
			if(g == G_Artificial)
			{
				const AuPoint up = static_cast<const AuScRoomVoid*>(part)->GravityUp(AuMatrix4x4());
				p["up"] = Vec(up.x, up.y, up.z);
			}
		}
		AuScFaceList faces;
		part->Faces(faces);
		if(!faces.isEmpty())
			AddGeometry(p, faces);
		parts.append(p);
	}
	root["parts"] = parts;

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
