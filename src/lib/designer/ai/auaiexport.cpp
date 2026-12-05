// AI assistance: writes a readable (JSON) description of a spacecraft design.
#include "auaiexport.h"
//
#include "auaiimport.h"
#include "aucombat.h"
#include "auglobal.h"
#include "auitem.h"
#include "auscdesign.h"
#include "auscface.h"
#include "auscparts.h"
#include "auscreport.h"
#include "austation.h"
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cmath>

namespace
{
	QJsonArray Vec(double x, double y, double z)
	{
		QJsonArray a;
		// Four places are plenty in feet, and keep the file small.
		a << std::floor(x*10000 + 0.5)/10000 << std::floor(y*10000 + 0.5)/10000 << std::floor(z*10000 + 0.5)/10000;
		return a;
	}

	// Faces share a per-part vertex list, so adjoining faces can be recognized.
	void AddGeometry(QJsonObject& out, const AuScFaceList& faces)
	{
		QJsonArray vertices;
		QJsonArray faceArray;
		QHash<QByteArray, int> index;
		const QStringList effects = AuAiImport::EffectNames();
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuScFace* face = *fi;
			QJsonArray loop;
			QJsonArray uv;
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
				uv.append(QJsonArray() << std::floor(v.TexCoord().x()*10000 + 0.5)/10000 << std::floor(v.TexCoord().y()*10000 + 0.5)/10000);
			}
			QJsonObject f;
			f["v"] = loop;
			f["uv"] = uv;
			const int effect = int(face->Effect());
			if(effect > 0 && effect <= effects.size())
				f["effect"] = effects[effect-1];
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

	QJsonArray Vec(const AuPoint& p)
	{
		return Vec(p.x, p.y, p.z);
	}

	AuPoint Direction(const AuPoint& from, const AuPoint& to)
	{
		AuPoint d(to - from);
		d.Unit();
		return d;
	}

	// Markers stand on their own plane: where they stand and which way they face.
	void AddPlacement(QJsonObject& out, const AuScIcon& icon)
	{
		AuScFaceList faces;
		icon.Faces(faces);
		if(faces.isEmpty())
			return;
		const AuScFace* face = *faces.cbegin();
		if(face->VertexCount() != 4)
			return;
		// Corners run left back, left front, right front, right back.
		const AuPoint origin = face->Vertex(0);
		const AuPoint right = Direction(origin, face->Vertex(3));
		const AuPoint forward = Direction(origin, face->Vertex(1));
		const double x = icon.IconLeft(), y = icon.IconBack();
		out["at"] = Vec(origin.x + right.x*x + forward.x*y, origin.y + right.y*x + forward.y*y,
				origin.z + right.z*x + forward.z*y);
		out["forward"] = Vec(forward);
		out["up"] = Vec(face->FaceNormal());
	}

	// What kind of part this is, beyond its faces.
	void AddDetails(QJsonObject& out, const AuScPart& part, quint16 id, const AuScDesign& design, const AuScReport& report)
	{
		const AuScIcon* icon = dynamic_cast<const AuScIcon*>(&part);
		if(icon && !dynamic_cast<const AuScSpaceVehicleLandingSystem*>(&part))	// Its strip is drawn, not placed.
			AddPlacement(out, *icon);

		const AuScStation* station = dynamic_cast<const AuScStation*>(&part);
		if(station || dynamic_cast<const AuScConsole*>(&part))
		{
			const AuStation op = part.OperatorStation(AuPoint(0, 0, 1));
			const AuPoint at = part.OperatorLoc();
			const AuPoint facing = Direction(op.OpM().Project(AuPoint(0, 0, 0)), op.OpM().Project(AuPoint(0, 1, 0)));
			QJsonObject o;
			o["at"] = Vec(at);
			o["facing"] = Vec(facing);
			if(station)
			{
				const char* positions[] = {"sit", "sitSwivel3D", "sitStationary", "stand", "standStationary"};
				const int pos = int(station->OperatorPos());
				if(pos >= 0 && pos < 5)
					o["position"] = positions[pos];
			}
			out["operator"] = o;
		}
		if(part.Module() != CID_Invalid)
			out["module"] = g_Au.CommodityName(part.Module());

		if(dynamic_cast<const AuScPanelCapacitor*>(&part) || dynamic_cast<const AuScPanelFTLDrive*>(&part)
				|| dynamic_cast<const AuScPanelLifeSupport*>(&part) || dynamic_cast<const AuScPanelManeuverDrive*>(&part)
				|| dynamic_cast<const AuScPanelPowerPlant*>(&part) || dynamic_cast<const AuScPanelSensor*>(&part)
				|| dynamic_cast<const AuScPanelShield*>(&part) || dynamic_cast<const AuScPanelWeapon*>(&part))
			out["servesSystem"] = report.SystemName(part.SightedSystem(id));

		// Volumes that belong to one station rather than the whole ship.
		if(report.FTLDrives().contains(id))
			out["ftlDriveVolume"] = double(design.FTLDriveVolume(id));
		if(report.WeaponBays().contains(id))
		{
			const quint32 volume = design.BayVolume(id);
			out["bayVolume"] = double(volume);
			if(part.Module() == CID_EnergyWeaponBayModule && volume)
			{
				const int beams = AuScDesign::BayWeaponProjectors(volume * CubicFeetPerCubicMeter());
				const AuScReportSysVolHash::const_iterator bi = report.WeaponBays().constFind(id);
				const quint8 quality = bi == report.WeaponBays().constEnd() ? 1 : (*bi).Quality();
				AuItemAmmo ammo(CID_ElectronBeam, quality, 0);
				const AuCombatWeapon bundle(&ammo, beams);
				out["beams"] = beams;
				out["bundleDamage"] = QJsonArray() << double(1 + bundle.m_w1.m_DamageMod)
						<< double(bundle.m_w1.m_Damage + bundle.m_w1.m_DamageMod);
				out["consecutiveFullShots"] = std::floor(report.CapacitorMax() / beams);
			}
		}

		const AuScConsoleFireControl* fire = dynamic_cast<const AuScConsoleFireControl*>(&part);
		if(fire)
			out["emitPoint"] = Vec(fire->WeaponEmitLoc());
		const AuScConsoleTransporter* transporter = dynamic_cast<const AuScConsoleTransporter*>(&part);
		if(transporter)
		{
			AuPointArray pads;
			transporter->PadLocs(pads);
			QJsonArray a;
			for(int i=0; i<pads.size(); i++)
				a.append(Vec(pads[i]));
			out["pads"] = a;
		}
		const AuScTurret* turret = dynamic_cast<const AuScTurret*>(&part);
		if(turret)
		{
			QJsonObject t;
			t["basePivot"] = Vec(turret->BasePivot());
			t["baseAxis"] = Vec(turret->BaseAxis());
			t["baseLimits"] = QJsonArray() << double(turret->BasePivotMin()) << double(turret->BasePivotMax());
			t["gunPivot"] = Vec(turret->GunPivot());
			t["gunAxis"] = Vec(turret->GunAxis());
			t["gunLimits"] = QJsonArray() << double(turret->GunPivotMin()) << double(turret->GunPivotMax());
			t["muzzle"] = Vec(turret->GunEmitLoc());
			t["muzzleDirection"] = Vec(turret->GunEmitVec());
			t["sight"] = Vec(turret->GunSightLoc());
			out["turret"] = t;
		}
		const AuScSpaceVehicleLauncher* launcher = dynamic_cast<const AuScSpaceVehicleLauncher*>(&part);
		if(launcher)
		{
			out["vehiclePark"] = Vec(launcher->VehicleParkLoc());
			out["vehicleExit"] = Vec(launcher->VehicleExitLoc());
		}
		const AuScSpaceVehicleLandingSystem* lander = dynamic_cast<const AuScSpaceVehicleLandingSystem*>(&part);
		if(lander)
		{
			AuMatrix4x4 m;
			if(lander->LandingSystemPosition(m))
			{
				// The game uses only the middle of the terminating edge and the direction along the strip.
				const AuPoint end = m.Project(AuPoint(0, 0, 0));
				out["terminatingEnd"] = Vec(end);
				out["direction"] = Vec(Direction(end, m.Project(AuPoint(0, 1, 0))));
			}
		}
		const AuScVehicleSpot* vehicle = dynamic_cast<const AuScVehicleSpot*>(&part);
		if(vehicle)
			out["vehicle"] = g_Au.CommodityName(vehicle->Commodity());
		const AuScItemSpot* item = dynamic_cast<const AuScItemSpot*>(&part);
		if(item)
		{
			out["item"] = g_Au.CommodityName(item->Commodity());
			out["switch"] = AuScItemSpot::SwitchName(item->Switch());
		}

		if(part.IsLight() || part.IsLightLens())
		{
			QJsonObject l;
			l["color"] = part.LightColor().name(QColor::HexArgb);
			const AuScLightBulb* bulb = dynamic_cast<const AuScLightBulb*>(&part);
			if(bulb)
			{
				l["at"] = Vec(bulb->LightLoc());
				l["linearFalloff"] = double(bulb->LightkL());
				l["quadraticFalloff"] = double(bulb->LightkQ());
				l["spot"] = bulb->IsSpotLight();
				if(bulb->IsSpotLight())
				{
					l["direction"] = Vec(bulb->LightDir());
					l["innerConeCosine"] = double(bulb->LightCosInnerCone());
					l["outerConeCosine"] = double(bulb->LightCosOuterCone());
				}
			}
			out["light"] = l;
		}

		const AuScPath* path = dynamic_cast<const AuScPath*>(&part);
		if(path)
		{
			QJsonArray segments;
			for(int i=0; i<path->PathSegments(); i++)
			{
				const AuScPathSeg& seg = path->PathSegment(i);
				QJsonObject o;
				o["from"] = Vec(seg.Loc1());
				o["to"] = Vec(seg.Loc2());
				if(seg.IsLadder())
					o["ladder"] = true;
				if(seg.LiftId())
				{
					o["lift"] = int(seg.LiftId());
					o["fromStop"] = seg.LiftStop1();
					o["toStop"] = seg.LiftStop2();
				}
				segments.append(o);
			}
			out["segments"] = segments;
		}

		const AuScDoor* door = dynamic_cast<const AuScDoor*>(&part);
		if(door)
		{
			QJsonObject d;
			d["automatic"] = door->IsAutomaticDoor();
			d["hullDoor"] = door->IsHullDoor();
			d["turboLiftDoor"] = door->IsTurboLiftDoor();
			d["initiallyLocked"] = door->IsInitiallyLocked();
			d["remoteSpacecraftDoor"] = door->IsRemoteSpacecraftDoor();
			d["remoteVehicleDoor"] = door->IsRemoteVehicleDoor();
			if(door->IsTurboLiftDoor())
				d["stop"] = door->StopName();
			out["door"] = d;
		}
		if(part.IsTurboLiftMesh())
		{
			// Where the car goes: each stop's offset from where the car was drawn.
			const AuScLift& lift = static_cast<const AuScLift&>(part);
			QJsonArray stops;
			foreach(const QString& name, lift.StopNames())
			{
				const AuPoint at = lift.StopMatrixAt(name).Translation();
				QJsonObject o;
				o["name"] = name;
				o["offset"] = QJsonArray() << at.x << at.y << at.z;
				stops.append(o);
			}
			out["stops"] = stops;
			out["atStop"] = lift.AtStop();
		}
		const AuScStatePart* stated = dynamic_cast<const AuScStatePart*>(&part);
		if(stated)
		{
			// "faces" show the current state; every state's extents are listed here.
			out["currentState"] = stated->StateName(stated->State());
			QJsonArray states;
			const QMap<quint8, QString> names = stated->StateNames();
			for(QMap<quint8, QString>::const_iterator si = names.constBegin(); si != names.constEnd(); ++si)
			{
				if(!stated->HasState(si.key()))
					continue;
				AuScPart* copy = stated->Clone();
				static_cast<AuScStatePart*>(copy)->AuScStatePart::SetState(si.key());
				AuScFaceList faces;
				copy->Faces(faces);
				QJsonObject o;
				o["name"] = si.value();
				if(!faces.isEmpty())
				{
					AuPoint lo, hi;
					bool first = true;
					for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
						for(int v=0; v<(*fi)->VertexCount(); v++)
						{
							const AuPoint p = (*fi)->Vertex(v);
							lo = first ? p : lo.Min(p);
							hi = first ? p : hi.Max(p);
							first = false;
						}
					o["min"] = Vec(lo);
					o["max"] = Vec(hi);
				}
				states.append(o);
				delete copy;
			}
			out["states"] = states;
		}
	}

	// Palette slots as faces number them. Slots not listed show the hull material's standard texture.
	QJsonObject Textures(const AuScDesign& design)
	{
		QJsonObject out;
		for(int slot=0; slot<SCTEXI_Count; slot++)
		{
			const quint16 library = design.TexturePaletteId(slot);
			const QImage& image = design.TexturePaletteImage(slot);
			QJsonObject o;
			if(library)
				o["library"] = AuTextureLibItem::LibraryTextureName(library);
			else if(!image.isNull())
			{
				QByteArray png;
				QBuffer buffer(&png);
				buffer.open(QIODevice::WriteOnly);
				image.save(&buffer, "PNG");
				o["width"] = image.width();
				o["height"] = image.height();
				o["png"] = QString::fromLatin1(png.toBase64());
			}
			else
				continue;
			out[QString::number(slot)] = o;
		}
		return out;
	}

	double Rounded(double v, double steps)
	{
		return std::floor(v * steps + 0.5) / steps;
	}

	// The designer's own figures for the design, so volumes can be checked and adjusted.
	QJsonObject Performance(const AuScDesign& design, const AuScReport& report)
	{
		QJsonObject out;
		out["massKg"] = Rounded(report.MassKg(), 1);
		out["accelerationMetersPerSec2"] = Rounded(report.ManeuverAcceleration() / FeetPerMeter(), 10);
		out["verticalAccelerationMetersPerSec2"] = Rounded(report.ManeuverAccelerationVertical() / FeetPerMeter(), 10);
		out["powerIdleTerawatts"] = Rounded(report.IdlePowerNoShields(), 10000);
		out["powerIdleShieldsUpTerawatts"] = Rounded(report.IdlePowerWithShields(), 10000);
		out["powerOutputTerawatts"] = Rounded(report.FuelBurnRate() * AuScReport::PowerPerFuel(), 100);
		out["capacitorTerajoules"] = Rounded(report.CapacitorMax(), 100);
		const double burn = report.IdlePowerNoShields() * 86400 / AuScReport::PowerPerFuel() + report.ManeuverFuelRate() * 86400;
		if(burn > 0)
			out["fuelDaysIdle"] = Rounded(report.FuelCapacity() / burn, 10);
		if(design.HullVolume())
			out["frameworkPercent"] = Rounded(100.0 * design.SkeletonVolume() / design.HullVolume(), 10);
		QJsonArray drives;
		for(AuScReportSysVolHash::const_iterator fi = report.FTLDrives().cbegin(); fi != report.FTLDrives().cend(); ++fi)
		{
			QJsonObject d;
			d["part"] = int(fi.key());
			d["volume"] = double((*fi).Volume());
			d["volumeToEngage"] = std::ceil(report.FTLDriveUnitsToEngageCuFt() / CubicFeetPerCubicMeter());
			d["terajoulesToEngage"] = Rounded(report.PowerNeededToEngageFTLDrive(fi.key(), 0), 100);
			drives.append(d);
		}
		if(!drives.isEmpty())
			out["ftlDrives"] = drives;
		if(design.ShieldVolume())
		{
			out["shieldHpPerSide"] = Rounded(report.ShieldCapacitor() / report.ShieldDissipatePerDamagePoint(), 1);
			out["shieldSideRefillTerajoules"] = Rounded(report.ShieldCapacitor(), 100);
		}
		// The designer's errors and warnings, without their markup.
		QStringList messages;
		report.OkToManufacture(messages, &design);
		QJsonArray problems;
		const QRegularExpression markup("<[^>]*>");
		foreach(QString message, messages)
		{
			message.remove(markup);
			if(message.startsWith("Error") || message.startsWith("Warning"))
				problems.append(message);
		}
		out["designerProblems"] = problems;
		return out;
	}
}

QByteArray AuAiExport::ToJson(const AuScDesign& design, const AuId& viewerId)
{
	QJsonObject root;
	root["format"] = "openshores-ai-export";
	root["version"] = 2;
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
	AuScReport report;
	design.ReportDesign(report);
	root["performance"] = Performance(design, report);
	const char* structures[] = {"hull", "starship", "spaceship", "deprecated", "station"};
	if(int(design.Structure()) >= 0 && int(design.Structure()) < SC_Count)
		root["structure"] = structures[int(design.Structure())];
	root["landingOrientation"] = design.LandingOrientationName();
	root["streamline"] = design.StreamlineName();
	AuPoint lowest, highest;
	report.Extents(lowest, highest);
	root["extents"] = QJsonObject{{"min", Vec(lowest)}, {"max", Vec(highest)}};
	root["textures"] = Textures(design);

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
			const AuScPart* other = all.value(part->AssociatedPartId());
			if(dynamic_cast<const AuScStatePart*>(other))
				p["associatedStateName"] = other->StateName(part->AssociatedPartState());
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
		AddDetails(p, *part, *ii, design, report);
		AuScFaceList faces;
		part->Faces(faces);
		if(!faces.isEmpty())
			AddGeometry(p, faces);
		parts.append(p);
	}
	QVector<QVector<AuPoint> > ends(parts.size());
	for(int i=0; i<parts.size(); i++)
		foreach(const QJsonValue& v, parts[i].toObject().value("segments").toArray())
			foreach(const char* key, QList<const char*>() << "from" << "to")
			{
				const QJsonArray a = v.toObject().value(key).toArray();
				ends[i].append(AuPoint(a[0].toDouble(), a[1].toDouble(), a[2].toDouble()));
			}
	for(int i=0; i<parts.size(); i++)
	{
		if(ends[i].isEmpty())
			continue;
		QJsonArray joins;
		for(int j=0; j<parts.size(); j++)
		{
			bool meet = false;
			for(int a=0; i != j && !meet && a<ends[i].size(); a++)
				for(int b=0; !meet && b<ends[j].size(); b++)
					meet = ends[i][a].FuzzyEquals(ends[j][b]);
			if(meet)
				joins.append(parts[j].toObject().value("id"));
		}
		QJsonObject p = parts[i].toObject();
		p["joins"] = joins;
		parts[i] = p;
	}
	root["parts"] = parts;

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
