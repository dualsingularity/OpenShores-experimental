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
// "room" is a mesh of interior walls that doors can cut. Give it a "ref" name to use it in a door.
// "door" is {"type":"door", "walls":["refA","refB"], "min":[x,y,z], "max":[x,y,z], "automatic":true}. The box spans the
// doorway through both walls, with its bottom at floor level. A door jig a sill's height above that floor is cut through
// the two rooms with the designer's own jig cut, then a room void and walk path are linked to the door's open state.
// "hullDoor" is the same, but its "walls" are a room and then a "hull" with a "ref". The box passes through the room wall and
// out through the hull. It also gets a hull void linked to its open state, which makes it a hull door.
// "window" is {"type":"window", "walls":["room","hullOrRoom"], "through":"x", "min":[x,y,z], "max":[x,y,z]}. The box is a window
// jig cut through both walls with the designer's own jig cut. "through" is the axis the box passes along.
// Weapon, medic, transporter and power relay stations, "troopPost", "podBay" and face "effect" are described in
// docs/ai/README.md.
// "console" is {"type":"console", "station":"helm"|"navigator"|"command", "at":[x,y,z], "look":[x,y,0]}: a swivel
// console with its chair, standing on the floor at "at", facing "look" (default front; a helm must face front).
// "panel" is {"system":"maneuverDrive"|"powerPlant"|"capacitor"|"lifeSupport", "center":[on the wall], "facing":[x,y,0]}.
// A top level "systems" object gives hull volumes in cubic meters.
// "deskStation" takes the same fields and makes a screen on a matching desk with a stool; "at" is the stool, on the floor.
// "station" is a desk station on furniture of any design: {"station":..., "at":[seat on floor], "look":[x,y,0],
// "screen":{"bottom":[x,y,z], "top":[x,y,z], "width":w}}. A mesh listed earlier must lie just behind the whole screen.
// Coordinates are design coordinates in feet (+x left, +y front, +z up). Faces are flat, convex triangles or quads.
#include "auaiimport.h"
//
#include "auglobal.h"
#include "auscdesign.h"
#include "auscface.h"
#include "auscparts.h"
#include "auscreporthelpers.h"
#include "audesign.h"
#include "augleffects.h"
#include "davehicle.h"
#include <algorithm>
#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QVector>
#include <cmath>

// Surface effect names, in SURFACE_EFFECT order from EFF_FTLDrive1.
QStringList AuAiImport::EffectNames()
{
	QStringList names = QStringList() << "ftl1" << "ftl2" << "ftl3" << "ftl4" << "lifeSupport" << "maneuverDrive"
			<< "powerPlant" << "sensor" << "shield";
	for(int i=1; i<=10; i++)
		names << QString("transporterPad%1").arg(i);
	for(int i=1; i<=10; i++)
		names << QString("weapon%1").arg(i);
	return names << "capacitor" << "hullFtl";
}

namespace
{
	const int c_MaxFileBytes = 4 * 1024 * 1024;
	const int c_MaxParts = 512;
	const int c_MaxVertices = 4000;
	const int c_MaxFaces = 4000;
	const int c_MaxVoidFaces = 64;
	const double c_MaxCoordinate = 2625;	// Half of the 1600 m design limit, in feet.
	const double c_MinEdge = 0.05;			// Feet.
	const double c_FlatTolerance = 0.01;	// Feet.
	const double c_TextureSize = 8;			// Feet per texture repeat.
	const float c_VoidOpacity = 0.25f;		// As on voids made in the designer.
	const double c_CharacterInset = 1.64;	// Feet that voids stay inside walls, and walk paths above floors.
	const double c_DoorSill = 0.2;			// Feet. A jig flush with the floor cuts a broken door.
	const double c_DoorReach = 3;			// Feet the door void and walk path extend beyond each side of the wall.
	const double c_MinDoorWidth = 5;		// Feet.
	const double c_MinDoorHeight = 6;		// Feet.
	const double c_MaxDoorThickness = 4;	// Feet.
	const double c_MinWindowSize = 0.5;		// Feet.
	const double c_GlassTextureSize = 1e12;	// So large that glass shows no pattern.

	// Doors given their own "texture": part id and slot.
	QHash<quint16, int> g_DoorTextures;
	// Ids of the parts already in the design, when new parts are read against them.
	QSet<quint16> g_Present;
	QHash<QString, quint16> g_LiftRefs;	// Existing turbo lifts named in "refs".
	QSet<quint16> g_LiftSeeds;			// Walk paths at new stops of those.
	const double c_HullVoidInset = 1;		// Feet inside the sides of a hull doorway.
	const double c_HullVoidReach = 4.6;		// Feet the hull void extends beyond a hull door, as on shipped designs.
	const double c_BunkSpacing = 2;		// Least height between one berth and another above it.
	const double c_MaxScreenGap = 0.3;		// Feet from a station screen back to the furniture under it.
	const double c_PanelLift = 0.05;		// Feet a wall panel stands out from its wall.
	const double c_PanelStandOff = 2;		// Feet in front of a panel that must be inside a room.
	const double c_SeatedEye = 4;			// Feet above the floor.
	// Crew climb until their middle is within 1 ft of a ladder end, then stand. A person's middle is about 3.3 ft up, so
	// the ends must be that high, and the top higher still or their feet are left inside the hatch.
	const double c_LadderFoot = 3.5;		// Feet the ladder path starts above the lower floor.
	const double c_RunwayMarker = 40;		// Feet. Default length of the recovery runway part, and twice its width.
	const double c_LadderHead = 4.5;		// Feet the ladder path ends above the upper floor.
	const double c_LadderUnder = 3.9;		// Feet below the upper floor where the ladder is first jointed,
	const double c_LadderOver = 1;			// and feet above it where it is jointed again.
	const double c_HullPathReach = 1.5;		// Feet the walk path extends beyond a hull door.

	typedef QHash<QString, quint16> AuAiRoomRefs;	// "ref" name to part id.
	QHash<QString, quint16> g_DoorRefs;			// "ref" name of a door or hatch to part id.
	QVector<QPair<AuPoint, AuPoint> > g_LadderEnds;	// Floor point of each ladder end and where its path ends.
	QHash<QString, quint16> g_VoidRefs;			// Room void "ref" names, for life support status panels.
	QHash<QString, quint16> g_BerthRefs;		// Berth "ref" names, for name plates.
	QSet<quint16> g_PlayerLadders;				// Pieces of ladders that are not meant as a crew route.
	QVector<AuPoint> g_PlayerTops;				// Their top ends, which no walk path may meet.
	QList<QList<quint16> > g_LiftLinks;			// Walk paths that each turbo lift connects to one another.

	// The extents of a part's faces as it is now. (ModelExtents of a door can stretch to the origin.)
	bool FaceExtents(const AuScPart& part, AuPoint& min, AuPoint& max)
	{
		AuScFaceList faces;
		part.Faces(faces);
		bool any = false;
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			for(int v=0; v<(*fi)->VertexCount(); v++)
			{
				const AuScPoint q = (*fi)->Vertex(v);
				if(!any)
					min = max = AuPoint(q.x, q.y, q.z);
				any = true;
				min = AuPoint(std::min(min.x, double(q.x)), std::min(min.y, double(q.y)), std::min(min.z, double(q.z)));
				max = AuPoint(std::max(max.x, double(q.x)), std::max(max.y, double(q.y)), std::max(max.z, double(q.z)));
			}
		}
		return any;
	}

	QHash<QString, quint16> g_WeaponRefs;		// "ref" name of a weapon station to part id.
	QHash<QString, quint32> g_BayVolumes;		// Weapon bay volumes, keyed by BayKey() of their stations.

	// Weapon bay volumes are stored against part ids, which change on import, so they travel keyed by position.
	QString BayKey(const AuPoint& operatorLoc)
	{
		return QString("bay@%1,%2,%3").arg(operatorLoc.x, 0, 'f', 1).arg(operatorLoc.y, 0, 'f', 1)
				.arg(operatorLoc.z, 0, 'f', 1);
	}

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

	QStringList SystemNames()
	{
		return QStringList() << "ftlDrive" << "maneuverDrive" << "powerPlant" << "capacitor" << "fuel" << "lifeSupport" << "hold"
				<< "sensor" << "shield" << "cryoBerth";
	}

	bool ReadPoint(const QJsonValue& value, AuPoint& out)
	{
		const QJsonArray a = value.toArray();
		if(a.size() != 3)
			return false;
		for(int k=0; k<3; k++)
			if(!a[k].isDouble() || !std::isfinite(a[k].toDouble()) || std::fabs(a[k].toDouble()) > c_MaxCoordinate)
				return false;
		out = AuPoint(a[0].toDouble(), a[1].toDouble(), a[2].toDouble());
		return true;
	}

	quint16 AddPart(AuScPart& part, const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		part.SetGroupName(obj.value("group").toString().left(64));
		const quint16 id = parts.AddPart(part);
		if(!id)
			error = "was rejected by the designer";
		return id;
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
			if(!ReadPoint(obj.value("up"), up) || Length(up) < c_MinEdge)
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

	// True if "p" lies on a level face of the void: its floor, or a raised deck within it.
	bool OnVoidFloor(const AuScPart& room, const AuPoint& p)
	{
		AuScFaceList faces;
		room.Faces(faces);
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
		{
			const AuPoint n = (*fi)->FaceNormal();
			if(std::fabs(n.z) < 0.999 || std::fabs((*fi)->Vertex(0).z - p.z) > c_MinEdge * 2)
				continue;
			int left = 0, right = 0;
			const int count = (*fi)->VertexCount();
			for(int k=0; k<count; k++)
			{
				const AuPoint a = (*fi)->Vertex(k), b = (*fi)->Vertex((k+1)%count);
				const double side = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
				left += side > 1e-3;
				right += side < -1e-3;
			}
			if(!left || !right)
				return true;
		}
		return false;
	}

	// True if the whole rectangle "lo" to "hi" is over level floor of the void at height "z", perhaps over several faces.
	bool OverVoidFloor(const AuScPart& room, const AuPoint& lo, const AuPoint& hi, double z)
	{
		AuPoint min, max;
		if(!room.ModelExtents(min, max) || z > max.z - 1)
			return false;
		for(int i=0; i<=4; i++)
			for(int j=0; j<=4; j++)
				if(!OnVoidFloor(room, AuPoint(lo.x + (hi.x - lo.x) * i / 4, lo.y + (hi.y - lo.y) * j / 4, z)))
					return false;
		return true;
	}

	// A swivel console with its own chair, placed on the floor like the designer's console commands do.
	quint16 AddConsole(AuScConsole& console, const QJsonObject& obj, const AuPoint& at, const AuPoint& look,
			AuScParts& parts, QString& error)
	{
		// At zero rotation a console faces the bow (+y).
		console.MakeIcon(at, float(std::atan2(-look.x, look.y)), AuMatrix4x4());
		AuPoint lo, hi;
		if(!console.ModelExtents(lo, hi))
		{
			error = "could not be made";
			return false;
		}

		// If the file has rooms, the whole console has to stand on the floor of one.
		bool anyVoid = false, onFloor = false;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			AuPoint min, max;
			if((*pi)->IsConsole() && (*pi)->ModelExtents(min, max) && std::fabs(min.z - lo.z) < c_MinEdge * 2
					&& lo.x < max.x - c_MinEdge && hi.x > min.x + c_MinEdge
					&& lo.y < max.y - c_MinEdge && hi.y > min.y + c_MinEdge)
			{
				error = "overlaps another console";
				return false;
			}
			if(!(*pi)->IsRoomVoid() || (*pi)->AssociatedPartId() || !(*pi)->ModelExtents(min, max))
				continue;
			anyVoid = true;
			onFloor = onFloor || OverVoidFloor(**pi, lo, hi, at.z);
		}
		if(anyVoid && !onFloor)
		{
			error = QString("must stand on the floor of a room void listed before it: \"at\" z at the void's bottom "
					"or a raised level part of it, and the whole %1 x %2 ft footprint over that floor").arg(hi.x - lo.x, 0, 'f', 1).arg(hi.y - lo.y, 0, 'f', 1);
			return false;
		}
		return AddPart(console, obj, parts, error);
	}

	bool ReadEffectNumber(const QJsonObject& obj, int& which, QString& error)
	{
		const double n = obj.value("effect").toDouble(1);
		if(n < 1 || n > 10 || n != std::floor(n))
		{
			error = "needs \"effect\", the number 1 to 10 of the surface effect it animates";
			return false;
		}
		which = int(n) - 1;
		return true;
	}

	// A weapon station and the type of bay it works.
	template<class T> bool EquipWeapon(T& part, const QJsonObject& obj, QString& error)
	{
		const QStringList names = QStringList() << "energy" << "ballistic" << "launcher" << "deployment" << "tractorBeam"
				<< "atmosphereCondenser" << "particleCollector" << "prospector" << "siphon" << "wildcatter";
		const COMMODITYID modules[] = { CID_EnergyWeaponBayModule, CID_BallisticWeaponBayModule,
				CID_WeaponLauncherBayModule, CID_WeaponDeploymentBayModule, CID_TractorBeamBayModule,
				CID_AtmosphereCondenserBayModule, CID_ParticleCollectorBayModule, CID_ProspectorBayModule,
				CID_SiphonBayModule, CID_WildcatterBayModule };
		const int bay = names.indexOf(obj.value("bay").toString());
		if(bay < 0)
		{
			error = "needs \"bay\": " + names.join(", ");
			return false;
		}
		AuPoint fire;
		if(!ReadPoint(obj.value("emit"), fire))
		{
			error = "needs \"emit\", the point outside the hull that the weapon fires from";
			return false;
		}
		int which = 0;
		if(!ReadEffectNumber(obj, which, error))
			return false;
		part.SetModule(modules[bay]);
		part.SetWhichEffect(which);
		part.SetEmitLoc(fire);
		return true;
	}

	template<class T> bool EquipMedic(T& part, const QJsonObject& obj, QString& error)
	{
		const QString unit = obj.value("unit").toString("surgery");
		if(unit != "surgery" && unit != "genetics" && unit != "cybernetics")
		{
			error = "needs \"unit\": surgery, genetics or cybernetics";
			return false;
		}
		const QJsonObject patient = obj.value("patient").toObject();
		const QString pose = patient.value("pose").toString("lie");
		AuPoint at, look;
		if(!ReadPoint(patient.value("at"), at) || !ReadPoint(patient.value("look"), look) || Length(look) < c_MinEdge
				|| std::fabs(look.z) > c_MinEdge || (pose != "lie" && pose != "sit" && pose != "stand"))
		{
			error = "needs \"patient\": {\"pose\": lie, sit or stand, \"at\": where they are, \"look\": a level direction, "
					"toward the head when lying}";
			return false;
		}
		const double len = Length(look);
		const AuPoint toward(at.x + look.x/len*FeetPerMeter(), at.y + look.y/len*FeetPerMeter(), at.z);
		part.SetModule(unit == "genetics" ? CID_GeneticsMedicalModule
				: unit == "cybernetics" ? CID_CyberneticsMedicalModule : CID_SurgeryMedicalModule);
		part.SetPatient(pose == "lie" ? AuScPart::Patient_Prone : pose == "sit" ? AuScPart::Patient_Sit
				: AuScPart::Patient_Stand, at, toward);
		return true;
	}

	template<class T> bool EquipTransporter(T& part, const QJsonObject& obj, QString& error)
	{
		const QString carries = obj.value("carries").toString("personnel");
		if(carries != "personnel" && carries != "vehicle")
		{
			error = "needs \"carries\": personnel or vehicle";
			return false;
		}
		const QJsonArray list = obj.value("pads").toArray();
		AuPointArray pads;
		for(int i=0; i<list.size() && i<=255; i++)
		{
			AuPoint p;
			if(!ReadPoint(list[i], p))
				break;
			pads.append(p);
		}
		if(list.isEmpty() || list.size() > 255 || pads.size() != list.size())
		{
			error = "needs \"pads\", 1 to 255 points on the floor where people are beamed";
			return false;
		}
		int which = 0;
		if(!ReadEffectNumber(obj, which, error))
			return false;
		part.SetModule(carries == "vehicle" ? CID_VehicleTransporterModule : CID_PersonnelTransporterModule);
		part.SetPadLocs(pads);
		part.SetWhichEffect(which);
		return true;
	}

	// Records the "ref" and bay volume of a weapon station that has just been added.
	bool NoteWeapon(quint16 id, const AuScPart& part, const QJsonObject& obj, QString& error)
	{
		if(!id)
			return false;
		const double volume = obj.value("volume").toDouble(-1);
		if(volume < 1 || volume > 1e9 || volume != std::floor(volume))
		{
			error = "needs \"volume\", the whole cubic meters of its weapon bay";
			return false;
		}
		if(g_BayVolumes.contains(BayKey(part.OperatorLoc())))
		{
			error = "has its operator in the same place as another weapon station's";
			return false;
		}
		g_BayVolumes.insert(BayKey(part.OperatorLoc()), quint32(volume));
		const QString ref = obj.value("ref").toString();
		if(g_WeaponRefs.contains(ref))
		{
			error = "reuses the \"ref\" of an earlier weapon station";
			return false;
		}
		if(!ref.isEmpty())
			g_WeaponRefs.insert(ref, id);
		return true;
	}

	bool ReadConsole(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at;
		if(!ReadPoint(obj.value("at"), at))
		{
			error = QString("needs \"at\", three numbers within +/-%1").arg(c_MaxCoordinate);
			return false;
		}
		AuPoint look(0, 1, 0);
		if(obj.contains("look") && (!ReadPoint(obj.value("look"), look) || std::fabs(look.z) > c_MinEdge
				|| Length(look) < c_MinEdge))
		{
			error = "needs \"look\" to be a level direction, such as [0,1,0]";
			return false;
		}
		const double len = Length(look);
		look = AuPoint(look.x / len, look.y / len, 0);

		const QString station = obj.value("station").toString();
		if(station == "helm")
		{
			if(look.y < 1 - c_MinEdge)
			{
				error = "is a helm, which must face forward: \"look\": [0,1,0]";
				return false;
			}
			AuScConsoleHelm console;
			return AddConsole(console, obj, at, look, parts, error);
		}
		if(station == "navigator")
		{
			AuScConsoleNavigator console;
			return AddConsole(console, obj, at, look, parts, error);
		}
		if(station == "command")
		{
			AuScConsoleCommand console;
			return AddConsole(console, obj, at, look, parts, error);
		}
		if(station == "sensor")
		{
			AuScConsoleSensor console;
			console.SetModule(CID_SensorModule);
			return AddConsole(console, obj, at, look, parts, error);
		}
		if(station == "shield")
		{
			AuScConsoleShield console;
			console.SetModule(CID_EnergyShieldModule);
			return AddConsole(console, obj, at, look, parts, error);
		}
		if(station == "engineer")
		{
			// The engineer position is what gives a starship its FTL drive.
			// As in the designer, a spacecraft that is not a starship takes an engineer with no drive: "ftl": "none".
			const QString ftl = obj.value("ftl").toString("warp1");
			if(ftl != "warp1" && ftl != "none")
			{
				error = "has an unknown \"ftl\" drive; use warp1, or none on a spacecraft that is not a starship";
				return false;
			}
			AuScConsoleEngineer console;
			console.SetModule(ftl == "none" ? CID_Invalid : CID_Warp1FTLDriveModule);
			return AddConsole(console, obj, at, look, parts, error);
		}
		// Emit points, patients and pads are set on the console after it is in place: placing it moves any it already has.
		if(station == "weapon")
		{
			AuScConsoleFireControl console;
			const quint16 id = AddConsole(console, obj, at, look, parts, error);
			return id && EquipWeapon(*static_cast<AuScConsoleFireControl*>(parts.value(id)), obj, error)
					&& NoteWeapon(id, *parts.value(id), obj, error);
		}
		if(station == "medic")
		{
			AuScConsoleMedic console;
			const quint16 id = AddConsole(console, obj, at, look, parts, error);
			return id && EquipMedic(*static_cast<AuScConsoleMedic*>(parts.value(id)), obj, error);
		}
		if(station == "transporter")
		{
			AuScConsoleTransporter console;
			const quint16 id = AddConsole(console, obj, at, look, parts, error);
			return id && EquipTransporter(*static_cast<AuScConsoleTransporter*>(parts.value(id)), obj, error);
		}
		if(station == "powerRelay")
		{
			AuScConsolePowerRelay console;
			return AddConsole(console, obj, at, look, parts, error);
		}
		error = "needs \"station\": helm, navigator, command, engineer, sensor, shield, weapon, medic, transporter or powerRelay";
		return false;
	}

	bool ReadWalkPath(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint from, to;
		if(!ReadPoint(obj.value("from"), from) || !ReadPoint(obj.value("to"), to))
		{
			error = QString("needs \"from\" and \"to\", each three numbers within +/-%1").arg(c_MaxCoordinate);
			return false;
		}
		if(Length(Sub(from, to)) < c_MinEdge)
		{
			error = "is a walk path with both ends in the same place";
			return false;
		}
		AuScPathWalk path;
		path.MakePath(from, to);
		return AddPart(path, obj, parts, error);
	}

	// An axis aligned box, wound clockwise as seen from outside like all designer solids.
	// A closed six-faced solid. Corner "c" is at the high end of x, y and z as bits 1, 2 and 4 of its index say.
	AuScFaceList Hexahedron(const AuPoint v[8])
	{
		const int corners[6][4] = {{0,2,3,1}, {4,5,7,6}, {0,1,5,4}, {2,6,7,3}, {0,4,6,2}, {1,3,7,5}};	// CCW from outside.
		AuScFaceList list;
		for(int f=0; f<6; f++)
		{
			AuPoint n = Cross(Sub(v[corners[f][2]], v[corners[f][0]]), Sub(v[corners[f][3]], v[corners[f][1]]));
			const double len = Length(n);
			n = AuPoint(n.x / len, n.y / len, n.z / len);
			AuScPoint p[4];
			for(int k=0; k<4; k++)
			{
				const AuPoint& c = v[corners[f][3-k]];
				p[k] = AuScPoint(c.x, c.y, c.z, 0, 0, n);
			}
			AuScFaceQuad face(p[0], p[1], p[2], p[3]);
			list.AddFace(face);
		}
		return list;
	}

	AuScFaceList Box(const AuPoint& lo, const AuPoint& hi)
	{
		AuPoint v[8];
		for(int c=0; c<8; c++)
			v[c] = AuPoint(c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z);
		return Hexahedron(v);
	}

	// A window jig with a four-cornered cross section: "outline" lists the corners, in order round the opening, as
	// pairs along the two axes other than "axis". Sets "lo" and "hi" on those axes to the outline's extents.
	bool ReadOutline(const QJsonValue& value, int axis, AuPoint& lo, AuPoint& hi, AuPoint corners[8], QString& error)
	{
		const QJsonArray list = value.toArray();
		const int a = axis == 0 ? 1 : 0, b = axis == 2 ? 1 : 2;
		double u[4], v[4];
		bool good = list.size() == 4;
		for(int i=0; good && i<4; i++)
		{
			const QJsonArray p = list.at(i).toArray();
			good = p.size() == 2 && p.at(0).isDouble() && p.at(1).isDouble()
					&& std::fabs(p.at(0).toDouble()) <= c_MaxCoordinate && std::fabs(p.at(1).toDouble()) <= c_MaxCoordinate;
			u[i] = p.at(0).toDouble();
			v[i] = p.at(1).toDouble();
		}
		int left = 0, right = 0;
		for(int i=0; good && i<4; i++)
		{
			const int j = (i+1) % 4, k = (i+2) % 4;
			const double turn = (u[j]-u[i]) * (v[k]-v[j]) - (v[j]-v[i]) * (u[k]-u[j]);
			left += turn > c_MinEdge;
			right += turn < -c_MinEdge;
		}
		if(!good || (left != 4 && right != 4))
		{
			error = "needs \"outline\" to be the four corners of a convex shape, in order, each as two numbers";
			return false;
		}
		if(right)		// Take them counter-clockwise, so the solid is never inside out.
		{
			std::swap(u[1], u[3]);
			std::swap(v[1], v[3]);
		}
		double min[3] = {lo.x, lo.y, lo.z}, max[3] = {hi.x, hi.y, hi.z};
		min[a] = *std::min_element(u, u+4);
		max[a] = *std::max_element(u, u+4);
		min[b] = *std::min_element(v, v+4);
		max[b] = *std::max_element(v, v+4);
		const int order[4] = {0, 1, 3, 2};		// Outline corner for each combination of the high ends of "a" and "b".
		for(int c=0; c<8; c++)
		{
			double q[3];
			q[axis] = c & (1 << axis) ? max[axis] : min[axis];
			const int i = order[((c >> a) & 1) | (((c >> b) & 1) << 1)];
			q[a] = u[i];
			q[b] = v[i];
			corners[c] = AuPoint(q[0], q[1], q[2]);
		}
		lo = AuPoint(min[0], min[1], min[2]);
		hi = AuPoint(max[0], max[1], max[2]);
		return true;
	}

	// A void filling a doorway from one position to another along the way through, inset from the doorway's sides.
	AuScFaceList Passage(AuPoint lo, AuPoint hi, bool throughX, double a, double b, double inset)
	{
		if(throughX)
		{
			lo.x = std::min(a, b);
			hi.x = std::max(a, b);
			lo.y += inset;
			hi.y -= inset;
		}
		else
		{
			lo.y = std::min(a, b);
			hi.y = std::max(a, b);
			lo.x += inset;
			hi.x -= inset;
		}
		AuScFaceList faces = Box(lo, hi);
		faces.SetOpacity(c_VoidOpacity);
		return faces;
	}

	// True if a room has corners at height "z": its floor, or the floor of an upper landing.
	bool HasLevel(const AuScPart& part, double z)
	{
		QSet<quint32> ids;
		part.VertexIds(ids);
		foreach(quint32 id, ids)
			if(std::fabs(part.VertexLoc(id).z - z) < c_MinEdge)
				return true;
		return false;
	}

	void NoteDoorRef(const QJsonObject& obj, quint16 doorId)
	{
		const QString ref = obj.value("ref").toString();
		if(!ref.isEmpty())
			g_DoorRefs.insert(ref, doorId);
	}

	// A new opening must not run into an opening or a fitting the design already has.
	bool ClearOfPresent(const AuScParts& parts, const AuPoint& lo, const AuPoint& hi, QString& error)
	{
		foreach(quint16 id, g_Present)
		{
			const AuScPart* part = parts.value(id);
			const bool opening = part->IsDoor() || part->Type() == AuScPart::Part_Window;
			if(!opening && !part->IsConsole() && part->Type() != AuScPart::Part_Decal
					&& !dynamic_cast<const AuScScreen*>(part))
				continue;
			AuPoint min, max;
			if(FaceExtents(*part, min, max) && lo.x < max.x - c_MinEdge && hi.x > min.x + c_MinEdge && lo.y < max.y - c_MinEdge
					&& hi.y > min.y + c_MinEdge && lo.z < max.z - c_MinEdge && hi.z > min.z + c_MinEdge)
			{
				error = QString("would cut into the existing %1 (part %2); move it or the new opening")
						.arg(part->TypeName()).arg(id);
				return false;
			}
		}
		return true;
	}

	bool ReadDoor(const QJsonObject& obj, AuScParts& parts, const AuAiRoomRefs& rooms, const AuAiRoomRefs& hulls, bool toHull,
			QString& error)
	{
		const QJsonArray walls = obj.value("walls").toArray();
		const quint16 first = rooms.value(walls.at(0).toString());
		const quint16 second = (toHull ? hulls : rooms).value(walls.at(1).toString());
		if(walls.size() != 2 || !first || !second || first == second)
		{
			error = toHull ? "needs \"walls\" to name the \"ref\" of a room and then of a hull, both listed before it"
					: "needs \"walls\" to name the \"ref\" of two different rooms listed before it";
			return false;
		}
		AuPoint lo, hi;
		if(!ReadPoint(obj.value("min"), lo) || !ReadPoint(obj.value("max"), hi))
		{
			error = "needs \"min\" and \"max\", each three numbers";
			return false;
		}
		const bool throughX = hi.x - lo.x < hi.y - lo.y;	// The thin horizontal side of the jig is the way through.
		const double thickness = throughX ? hi.x - lo.x : hi.y - lo.y;
		const double width = throughX ? hi.y - lo.y : hi.x - lo.x;
		if(thickness < c_MinEdge || thickness > c_MaxDoorThickness || width < c_MinDoorWidth || hi.z - lo.z < c_MinDoorHeight)
		{
			error = QString("needs a box at least %1 ft wide and %2 ft high, and no more than %3 ft thick")
					.arg(c_MinDoorWidth).arg(c_MinDoorHeight).arg(c_MaxDoorThickness);
			return false;
		}

		foreach(quint16 room, toHull ? QList<quint16>() << first : QList<quint16>() << first << second)
		{
			if(!HasLevel(*parts.value(room), lo.z))
			{
				error = "needs the bottom of its box level with the floor of both rooms";
				return false;
			}
		}

		AuPoint roomMin, roomMax;
		parts.value(first)->ModelExtents(roomMin, roomMax);
		const double roomCenter = throughX ? (roomMin.x + roomMax.x) / 2 : (roomMin.y + roomMax.y) / 2;

		if(!ClearOfPresent(parts, lo, hi, error))
			return false;

		// Cut the two walls with a temporary door jig, exactly as the designer's jig cut does.
		AuScDoorJig jig;
		const AuPoint sill(lo.x, lo.y, lo.z + c_DoorSill);
		jig.AddFaces(Box(sill, hi));
		const quint16 jigId = AddPart(jig, obj, parts, error);
		if(!jigId)
			return false;
		AuScSelection selection;
		selection.insert(first, AuScSelectInfo());
		selection.insert(second, AuScSelectInfo());
		selection.insert(jigId, AuScSelectInfo());
		AuScParts added, changed, deleted;
		const bool cut = parts.JigCutParts(AuId(), selection, added, changed, deleted);
		parts.DeletePart(jigId, deleted);

		quint16 doorId = 0;
		if(cut)
			for(AuScParts::const_iterator pi = added.cbegin(); pi != added.cend(); ++pi)
				if((*pi)->IsDoor())
					doorId = pi.key();
		if(doorId)
			parts.value(doorId)->SetState(AuScDoor::Closed);	// The jig cut leaves the new door showing its empty open state.
		// A good cut leaves a door that lies wholly between the two ends of the jig.
		AuPoint doorMin, doorMax;
		AuScFaceList closed;
		if(doorId)
			parts.value(doorId)->Faces(closed);
		if(!closed.empty())
			closed.Extents(doorMin, doorMax);
		const double nearSide = throughX ? doorMin.x : doorMin.y;
		const double farSide = throughX ? doorMax.x : doorMax.y;
		if(closed.empty() || !changed.contains(first) || !changed.contains(second) || deleted.size() != 1
				|| farSide - nearSide < c_MinEdge || nearSide < (throughX ? lo.x : lo.y) + c_FlatTolerance
				|| farSide > (throughX ? hi.x : hi.y) - c_FlatTolerance)
		{
			error = "could not be cut; the box must pass completely through both walls, "
					"start at floor level and stay below the ceiling";
			return false;
		}
		if(obj.contains("texture"))
		{
			const int slot = obj.value("texture").toInt(-1);
			if(slot < 0 || slot > 14)
			{
				error = "has a texture slot outside 0 to 14";
				return false;
			}
			g_DoorTextures.insert(doorId, slot);
		}
		NoteDoorRef(obj, doorId);
		AuScPart* door = parts.value(doorId);
		door->SetGroupName(obj.value("group").toString().left(64));
		if(toHull)
			door->SetHullDoor(true);	// As the designer marks a door that has both a room void and a hull void.
		else
			door->SetDoorProperties(obj.value("automatic").toBool(true) ? Qt::Checked : Qt::Unchecked, Qt::PartiallyChecked,
					Qt::PartiallyChecked, Qt::PartiallyChecked, Qt::PartiallyChecked);

		// The passage, present only while the door is open: voids and a walk path linked to the open state.
		const double mid = (nearSide + farSide) / 2;
		const double reach = (farSide - nearSide) / 2 + c_DoorReach;
		const double out = mid > roomCenter ? 1 : -1;		// Which way leads from the first room through the door.
		const double outerFace = out > 0 ? farSide : nearSide;
		const double inside = mid - out * reach;
		// A hull door's room void ends just past the door, and the hull void carries on from the middle of it.
		const double roomEnd = toHull ? outerFace + out * c_MinEdge : mid + out * reach;
		const double pathEnd = toHull ? outerFace + out * c_HullPathReach : mid + out * reach;

		AuScRoomVoid passage;
		passage.AddFaces(Passage(lo, hi, throughX, inside, roomEnd, c_CharacterInset));
		if(!SetGravity(passage, obj, error))
			return false;
		passage.SetAssociatedPart(doorId, AuScDoor::Open);
		if(!AddPart(passage, obj, parts, error))
			return false;
		if(toHull)
		{
			AuScHullVoid outlet;
			outlet.AddFaces(Passage(lo, hi, throughX, mid, outerFace + out * c_HullVoidReach, c_HullVoidInset));
			outlet.SetAssociatedPart(doorId, AuScDoor::Open);
			if(!AddPart(outlet, obj, parts, error))
				return false;
		}
		AuPoint from((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z + c_CharacterInset);
		AuPoint to(from);
		if(throughX)
		{
			from.x = inside;
			to.x = pathEnd;
		}
		else
		{
			from.y = inside;
			to.y = pathEnd;
		}
		AuScPathWalk path;
		path.MakePath(from, to);
		path.SetAssociatedPart(doorId, AuScDoor::Open);
		return AddPart(path, obj, parts, error);
	}

	double Axis(const AuPoint& p, int axis)
	{
		return axis == 0 ? p.x : axis == 1 ? p.y : p.z;
	}

	bool ReadWindow(const QJsonObject& obj, AuScParts& parts, const AuAiRoomRefs& rooms, const AuAiRoomRefs& hulls, QString& error)
	{
		const QJsonArray walls = obj.value("walls").toArray();
		const quint16 first = rooms.value(walls.at(0).toString());
		const QString other = walls.at(1).toString();
		const bool toHull = hulls.contains(other);
		const quint16 second = toHull ? hulls.value(other) : rooms.value(other);
		if(walls.size() != 2 || !first || !second || first == second)
		{
			error = "needs \"walls\" to name the \"ref\" of a room, then of a hull or another room, both listed before it";
			return false;
		}
		const QString through = obj.value("through").toString();
		const int axis = through == "x" ? 0 : through == "y" ? 1 : through == "z" ? 2 : -1;
		AuPoint lo, hi;
		if(axis < 0 || !ReadPoint(obj.value("min"), lo) || !ReadPoint(obj.value("max"), hi))
		{
			error = "needs \"through\" (x, y or z), and \"min\" and \"max\", each three numbers";
			return false;
		}
		AuPoint corners[8];
		const bool outlined = obj.contains("outline");		// Then "min" and "max" only matter along "through".
		if(outlined && !ReadOutline(obj.value("outline"), axis, lo, hi, corners, error))
			return false;
		const double size[3] = {hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
		for(int k=0; k<3; k++)
			if(size[k] < c_MinWindowSize)
			{
				error = QString("needs a box at least %1 ft on every side, with \"min\" below \"max\"").arg(c_MinWindowSize);
				return false;
			}

		// A box that runs past the edge of a wall still cuts, but leaves a ragged opening. Keep it within each room.
		foreach(quint16 room, toHull ? QList<quint16>() << first : QList<quint16>() << first << second)
		{
			AuPoint roomMin, roomMax;
			parts.value(room)->ModelExtents(roomMin, roomMax);
			for(int k=0; k<3; k++)
				if(k != axis && (Axis(lo, k) < Axis(roomMin, k) + c_MinEdge || Axis(hi, k) > Axis(roomMax, k) - c_MinEdge))
				{
					error = "needs a box that stays inside the edges of the room's wall, clear of floor, ceiling and corners";
					return false;
				}
		}

		if(!ClearOfPresent(parts, lo, hi, error))
			return false;

		// Cut the two walls with a temporary window jig, exactly as the designer's jig cut does.
		AuScWindowJig jig;
		jig.AddFaces(outlined ? Hexahedron(corners) : Box(lo, hi));
		const quint16 jigId = AddPart(jig, obj, parts, error);
		if(!jigId)
			return false;
		AuScSelection selection;
		selection.insert(first, AuScSelectInfo());
		selection.insert(second, AuScSelectInfo());
		selection.insert(jigId, AuScSelectInfo());
		AuScParts added, changed, deleted;
		const bool cut = parts.JigCutParts(AuId(), selection, added, changed, deleted);
		parts.DeletePart(jigId, deleted);

		// Both walls were hit only if the panes came out see-through: one pane for a hull, one each for two rooms.
		bool good = cut && changed.contains(first) && changed.contains(second) && deleted.size() == 1
				&& added.size() == (toHull ? 1 : 2);
		for(AuScParts::const_iterator pi = added.cbegin(); good && pi != added.cend(); ++pi)
		{
			AuScFaceList faces;
			parts.value(pi.key())->Faces(faces);
			good = !faces.empty();
			foreach(const AuScFace* face, faces)
				good = good && face->Opacity() < 1;
			if(good)
			{
				AuPoint paneMin, paneMax;		// Each pane has to fill the opening.
				faces.Extents(paneMin, paneMax);
				for(int k=0; k<3; k++)
					good = good && (k == axis || (Axis(paneMin, k) < Axis(lo, k) + c_MinEdge && Axis(paneMax, k) > Axis(hi, k) - c_MinEdge));
			}
			parts.value(pi.key())->SetGroupName(obj.value("group").toString().left(64));
		}
		if(!good)
			error = "could not be cut; the box must pass completely through one surface of each wall";
		return good;
	}

	// Corners of the faces that asked for "fit", collected while one file is read.
	QVector<QVector<AuPoint> > g_Fitted;
	bool g_WrapLong = false;

	bool IsFitted(const AuScFace& face)
	{
		AuPoint lo, hi;
		face.Extents(lo, hi);
		foreach(const QVector<AuPoint>& points, g_Fitted)
		{
			AuPoint a = points[0], b = points[0];
			foreach(const AuPoint& q, points)
			{
				a = AuPoint(std::min(a.x, q.x), std::min(a.y, q.y), std::min(a.z, q.z));
				b = AuPoint(std::max(b.x, q.x), std::max(b.y, q.y), std::max(b.z, q.z));
			}
			if(Length(Sub(a, lo)) < c_MinEdge && Length(Sub(b, hi)) < c_MinEdge)
				return true;
		}
		return false;
	}

	// Stretches one copy of the texture over an upright or level face, by unwrapping it at unit size.
	void FitTexture(AuScFace& face, const AuPoint& lo, const AuPoint& hi)
	{
		const double sx = hi.x - lo.x > c_MinEdge ? 1 / (hi.x - lo.x) : 1;
		const double sy = hi.y - lo.y > c_MinEdge ? 1 / (hi.y - lo.y) : 1;
		const double sz = hi.z - lo.z > c_MinEdge ? 1 / (hi.z - lo.z) : 1;
		AuMatrix4x4 shift, stretch;		// Applied one after the other, so their order is plain.
		shift.Translate(-lo.x, -lo.y, -lo.z);
		stretch.Scale(sx, sy, sz);
		const int axis = std::fabs(face.FaceNormal().z) > 0.99 ? 1 : 2;
		face.Transform(shift);
		face.Transform(stretch);
		face.TextureUnwrap(face.TextureIndex(), 1, true, axis, AuMatrix4x4());
		face.Transform(stretch.Inverse());
		face.Transform(shift.Inverse());
	}

	// With "hullWrap": "long", how the texture lies on one hull face as the file gave it, before any openings
	// were cut, so that all the pieces left of a face share one mapping.
	struct AuAiLongWrap
	{
		AuPoint m_Normal, m_Point, m_Lo, m_Hi;
		AuMatrix4x4 m_Plane;
		bool m_Room;
		bool m_Between;							// Has a second fore-and-aft edge, so whole rows can be fitted.
		AuPoint m_From, m_Along, m_To, m_ToAlong;	// The lower and upper edges.
		double m_Rows;							// Texture repeats from one to the other.
	};
	QVector<AuAiLongWrap> g_LongWraps;

	// Rows of the texture follow the face's lower fore-and-aft edge, starting on it, and columns are counted from y = 0.
	// Faces without such an edge, like the stern, keep the ordinary mapping.
	// "own" and "ownNormal" describe the face; "corners" and "normal" the shape the rows are fitted to, which for half
	// of a twisted quad is the whole quad.
	void AddLongWrap(const QVector<AuPoint>& own, const AuPoint& ownNormal, const QVector<AuPoint>& corners,
			const AuPoint& normal, bool room)
	{
		AuPoint middle(0, 0, 0);
		foreach(const AuPoint& q, corners)
			middle = AuPoint(middle.x + q.x / corners.size(), middle.y + q.y / corners.size(), middle.z + q.z / corners.size());
		bool found = false;
		double best = 0;
		AuPoint from, along;
		for(int k=0; k<corners.size(); k++)
		{
			const AuPoint a = corners[k], b = corners[(k + 1) % corners.size()];
			const AuPoint d = Sub(b, a);
			const double len = Length(d);
			if(len < c_MinEdge || std::fabs(d.y) < 0.7 * len)
				continue;
			// Lowest first, then outermost.
			const double score = (a.z + b.z) / 2 - 0.001 * std::fabs(a.x + b.x) / 2;
			if(found && score >= best)
				continue;
			found = true;
			best = score;
			from = a;
			const double sign = d.y > 0 ? 1 : -1;
			along = AuPoint(sign * d.x / len, sign * d.y / len, sign * d.z / len);
		}
		if(!found)
			return;
		AuPoint up = Cross(normal, along);
		const double upLen = Length(up);
		up = AuPoint(up.x / upLen, up.y / upLen, up.z / upLen);
		const AuPoint toMiddle = Sub(middle, from);
		if(up.x*toMiddle.x + up.y*toMiddle.y + up.z*toMiddle.z < 0)
			up = AuPoint(-up.x, -up.y, -up.z);
		const double back = from.y / along.y;
		AuAiLongWrap wrap;
		wrap.m_Room = room;
		wrap.m_From = from;
		wrap.m_Along = along;
		// The upper edge is the other fore-and-aft one farthest up the face.
		double farthest = c_MinEdge, width = 0;
		wrap.m_Between = false;
		for(int k=0; k<corners.size(); k++)
		{
			const AuPoint a = corners[k], b = corners[(k + 1) % corners.size()];
			const AuPoint d = Sub(b, a);
			const double len = Length(d);
			if(len < c_MinEdge || std::fabs(d.y) < 0.7 * len)
				continue;
			const AuPoint m((a.x + b.x) / 2 - from.x, (a.y + b.y) / 2 - from.y, (a.z + b.z) / 2 - from.z);
			const double rise = m.x*up.x + m.y*up.y + m.z*up.z;
			if(rise <= farthest)
				continue;
			farthest = rise;
			width = rise;
			wrap.m_Between = true;
			wrap.m_To = a;
			wrap.m_ToAlong = AuPoint(d.x / len, d.y / len, d.z / len);
		}
		// Hull plating has two rows to a repeat and room panels one; fit a whole number of them across the face.
		const double row = room ? 1 : 0.5;
		wrap.m_Rows = row * std::max(1.0, std::floor(width / (c_TextureSize * row) + 0.5));
		wrap.m_Normal = ownNormal;
		wrap.m_Point = own[0];
		wrap.m_Lo = wrap.m_Hi = own[0];
		foreach(const AuPoint& q, own)
		{
			wrap.m_Lo = AuPoint(std::min(wrap.m_Lo.x, q.x), std::min(wrap.m_Lo.y, q.y), std::min(wrap.m_Lo.z, q.z));
			wrap.m_Hi = AuPoint(std::max(wrap.m_Hi.x, q.x), std::max(wrap.m_Hi.y, q.y), std::max(wrap.m_Hi.z, q.z));
		}
		wrap.m_Plane = AuMatrix4x4(AuPoint(from.x - along.x*back, 0, from.z - along.z*back), along, up);
		g_LongWraps.append(wrap);
	}

	void FitRows(AuScFace& face, const AuAiLongWrap& w)
	{
		for(int k=0; k<face.VertexCount(); k++)
		{
			const AuPoint p = face.Vertex(k);
			const double a = (p.y - w.m_From.y) / w.m_Along.y, b = (p.y - w.m_To.y) / w.m_ToAlong.y;
			const AuPoint low(w.m_From.x + w.m_Along.x*a, p.y, w.m_From.z + w.m_Along.z*a);
			const AuPoint high(w.m_To.x + w.m_ToAlong.x*b, p.y, w.m_To.z + w.m_ToAlong.z*b);
			const AuPoint span = Sub(high, low), here = Sub(p, low);
			const double size = span.x*span.x + span.y*span.y + span.z*span.z;
			const double t = size < c_MinEdge*c_MinEdge ? 0 : (here.x*span.x + here.y*span.y + here.z*span.z) / size;
			const QPointF want(p.y / c_TextureSize, w.m_Rows * std::min(1.0, std::max(0.0, t)));
			face.TextureMove(k, want - face.Vertex(k).TexCoord());
		}
	}

	struct AuAiWrapFace
	{
		QVector<AuPoint> m_Corners;
		AuPoint m_Normal;
	};

	// Registers the faces of one part, taking two triangles that share an edge and nearly face the same way as the
	// two halves of one twisted quad.
	void AddLongWraps(const QVector<AuAiWrapFace>& faces, bool room)
	{
		QVector<int> partner(faces.size(), -1);
		QVector<QVector<AuPoint> > quads(faces.size());
		for(int i=0; i<faces.size(); i++)
		{
			if(faces[i].m_Corners.size() != 3 || partner[i] >= 0)
				continue;
			double best = 0.9;
			for(int j=i+1; j<faces.size(); j++)
			{
				const AuPoint a = faces[i].m_Normal, b = faces[j].m_Normal;
				const double dot = a.x*b.x + a.y*b.y + a.z*b.z;
				if(faces[j].m_Corners.size() != 3 || partner[j] >= 0 || dot <= best)
					continue;
				QVector<AuPoint> shared, mine, theirs;
				foreach(const AuPoint& p, faces[i].m_Corners)
				{
					bool both = false;
					foreach(const AuPoint& q, faces[j].m_Corners)
						both = both || Length(Sub(p, q)) < c_MinEdge;
					(both ? shared : mine).append(p);
				}
				if(shared.size() != 2)
					continue;
				foreach(const AuPoint& q, faces[j].m_Corners)
					if(Length(Sub(q, shared[0])) >= c_MinEdge && Length(Sub(q, shared[1])) >= c_MinEdge)
						theirs.append(q);
				if(theirs.size() != 1)
					continue;
				best = dot;
				partner[i] = j;
				quads[i] = QVector<AuPoint>() << mine[0] << shared[0] << theirs[0] << shared[1];
			}
			if(partner[i] >= 0)
				partner[partner[i]] = i;
		}
		for(int i=0; i<faces.size(); i++)
		{
			const int j = partner[i];
			if(j < 0)
			{
				AddLongWrap(faces[i].m_Corners, faces[i].m_Normal, faces[i].m_Corners, faces[i].m_Normal, room);
				continue;
			}
			const AuPoint a = faces[i].m_Normal, b = faces[j].m_Normal;
			AuPoint mean(a.x + b.x, a.y + b.y, a.z + b.z);
			const double len = Length(mean);
			mean = AuPoint(mean.x / len, mean.y / len, mean.z / len);
			AddLongWrap(faces[i].m_Corners, faces[i].m_Normal, quads[qMin(i, j)], mean, room);
		}
	}

	bool ApplyLongWrap(AuScFace& face, bool room)
	{
		// The middle of the vertices lies on the face; the middle of the box around a slanted face need not.
		AuPoint c(0, 0, 0);
		for(int k=0; k<face.VertexCount(); k++)
		{
			const AuPoint p = face.Vertex(k);
			c = AuPoint(c.x + p.x / face.VertexCount(), c.y + p.y / face.VertexCount(), c.z + p.z / face.VertexCount());
		}
		const AuPoint n = face.FaceNormal();
		foreach(const AuAiLongWrap& w, g_LongWraps)
		{
			const AuPoint off = Sub(c, w.m_Point);
			if(w.m_Room == room && n.x*w.m_Normal.x + n.y*w.m_Normal.y + n.z*w.m_Normal.z > 0.999 && std::fabs(off.x*w.m_Normal.x + off.y*w.m_Normal.y + off.z*w.m_Normal.z) < c_MinEdge
					&& c.x > w.m_Lo.x - c_MinEdge && c.x < w.m_Hi.x + c_MinEdge && c.y > w.m_Lo.y - c_MinEdge && c.y < w.m_Hi.y + c_MinEdge
					&& c.z > w.m_Lo.z - c_MinEdge && c.z < w.m_Hi.z + c_MinEdge)
			{
				face.TextureProject(face.TextureIndex(), c_TextureSize, w.m_Plane);
				if(w.m_Between)
					FitRows(face, w);
				return true;
			}
		}
		return false;
	}

	// Gives each of those doors one copy of its texture over each side of the whole door, however many faces the cut made of it, and the
	// ordinary repeat on its edges. Any paint the faces took from the walls is removed.
	QByteArray FaceKey(const AuScFace& face)
	{
		QByteArray key;
		for(int k=0; k<face.VertexCount(); k++)
		{
			const AuScPoint q = face.Vertex(k);
			key += QByteArray::number(q.x, 'f', 3) + ',' + QByteArray::number(q.y, 'f', 3) + ','
					+ QByteArray::number(q.z, 'f', 3) + ';';
		}
		return key;
	}

	// The pieces a cut leaves of an existing wall are aligned to the grid as imported walls are. Faces the cut did not
	// touch keep whatever mapping they had.
	void RetextureCuts(const AuScPart& before, AuScPart& after)
	{
		AuScFaceList old, faces;
		before.Faces(old);
		after.Faces(faces);
		QSet<QByteArray> known;
		for(AuScFaceList::const_iterator fi = old.cbegin(); fi != old.cend(); ++fi)
			known.insert(FaceKey(**fi));
		for(AuScFaceList::iterator fi = faces.begin(); fi != faces.end(); ++fi)
			if(!known.contains(FaceKey(**fi)))
				(*fi)->TextureUnwrap((*fi)->TextureIndex(), c_TextureSize, true,
						std::fabs((*fi)->FaceNormal().z) > 0.99 ? 1 : 2, AuMatrix4x4());
		after.SetFaces(faces);
	}

	QByteArray PartBytes(const AuScPart& part)
	{
		QByteArray bytes;
		QDataStream out(&bytes, QIODevice::WriteOnly);
		part >> out;
		return bytes;
	}

	void TextureDoors(AuScParts& parts)
	{
		for(QHash<quint16, int>::const_iterator di = g_DoorTextures.constBegin(); di != g_DoorTextures.constEnd(); ++di)
		{
			AuScPart* door = parts.value(di.key());
			AuScFaceList faces;
			door->Faces(faces);
			if(faces.empty())
				continue;
			AuPoint lo, hi;
			faces.Extents(lo, hi);
			const bool throughX = hi.x - lo.x < hi.y - lo.y;
			const bool flat = hi.z - lo.z < std::min(hi.x - lo.x, hi.y - lo.y);	// A floor hatch.
			for(AuScFaceList::iterator fi = faces.begin(); fi != faces.end(); ++fi)
			{
				const AuPoint n = (*fi)->FaceNormal();
				const quint8 tex = quint8(di.value());
				(*fi)->SetPaint(QColor(0, 0, 0, 0));
				(*fi)->TextureUnwrap(tex, c_TextureSize, true, std::fabs(n.z) > 0.99 ? 1 : 2, AuMatrix4x4());
				if(std::fabs(flat ? n.z : throughX ? n.x : n.y) > 0.9)
					FitTexture(**fi, lo, hi);
			}
			door->SetFaces(faces);
		}
	}

	// A jig cut leaves its linings untextured and smears the textures on the pieces it joins, so map every visible face
	// afresh once all the cutting is done. Faces keep their palette slots. Stations keep their screens as made.
	void Retexture(AuScParts& parts, int glassTexture)
	{
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			if(g_Present.contains(pi.key()))
				continue;				// Existing walls keep their mapping; see RetextureCuts.
			AuScPart* part = parts.value(pi.key());
			const bool glass = part->Type() == AuScPart::Part_Window;
			if(!glass && !part->IsHullMesh() && !part->IsRoomMesh() && !part->IsDoor() && part->Type() != AuScPart::Part_Mesh)
				continue;
			AuScFaceList faces;
			part->Faces(faces);
			if(faces.empty())
				continue;
			// Not foreach: copying a face list copies the faces.
			for(AuScFaceList::iterator fi = faces.begin(); fi != faces.end(); ++fi)
			{
				// Align to the grid, or cut and slanted pieces come out rotated: +Z up the face, or +Y on floors and ceilings.
				const int axis = std::fabs((*fi)->FaceNormal().z) > 0.99 ? 1 : 2;
				// Glass gets a plain tint, as on shipped designs: every corner samples the same point of the texture.
				const quint8 tex = glass && glassTexture >= 0 ? quint8(glassTexture) : (*fi)->TextureIndex();
				(*fi)->TextureUnwrap(tex, glass ? c_GlassTextureSize : c_TextureSize, true, axis, AuMatrix4x4());
				if(!glass && IsFitted(**fi))
				{
					AuPoint lo, hi;
					(*fi)->Extents(lo, hi);
					FitTexture(**fi, lo, hi);
				}
				else if(part->IsHullMesh() || part->IsRoomMesh())
					ApplyLongWrap(**fi, part->IsRoomMesh());
			}
			part->SetFaces(faces);
		}
	}

	struct AuAiFace
	{
		QVector<int> m_V;
		int m_Texture;
		QColor m_Paint;			// Optional "paint": "#aarrggbb".
		bool m_Fit;				// Optional "fit": one copy of the texture covers the face.
		double m_Glow;			// Optional "selfIllumination": 0 lit naturally, 1 fully self lit.
		int m_Effect;			// Optional "effect": a SURFACE_EFFECT.
	};

	bool ReadShape(const QJsonObject& obj, AuScParts& parts, AuAiRoomRefs& rooms, AuAiRoomRefs& hulls, QString& error)
	{
		const QString type = obj.value("type").toString();
		const bool solid = type != "mesh" && type != "room";			// Hulls and voids must be closed.
		const int minElements = solid ? 4 : 1;
		const int maxFaces = type == "roomVoid" ? c_MaxVoidFaces : c_MaxFaces;

		const QJsonArray vertexArray = obj.value("vertices").toArray();
		const int minVertices = solid ? 4 : 3;
		if(vertexArray.size() < minVertices || vertexArray.size() > c_MaxVertices)
		{
			error = QString("needs %1 to %2 vertices").arg(minVertices).arg(c_MaxVertices);
			return false;
		}
		QVector<AuPoint> verts;
		for(int i=0; i<vertexArray.size(); i++)
		{
			AuPoint p;
			if(!ReadPoint(vertexArray[i], p))
			{
				error = QString("vertex %1 must be three numbers within +/-%2").arg(i).arg(c_MaxCoordinate);
				return false;
			}
			for(int j=0; j<verts.size(); j++)
				if(Length(Sub(p, verts[j])) < c_MinEdge)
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
		QVector<AuAiFace> faces;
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
			AuAiFace face;
			face.m_Texture = f.value("texture").toInt(0);
			if(face.m_Texture < 0 || face.m_Texture > 14)
			{
				error = where + "has a texture slot outside 0 to 14";
				return false;
			}
			face.m_Fit = f.value("fit").toBool(false);
			face.m_Effect = EFF_None;
			if(f.contains("effect"))
			{
				const int index = AuAiImport::EffectNames().indexOf(f.value("effect").toString());
				if(index < 0)
				{
					error = where + "has an unknown \"effect\"; use one of " + AuAiImport::EffectNames().join(", ");
					return false;
				}
				face.m_Effect = EFF_FTLDrive1 + index;
			}
			face.m_Glow = f.value("selfIllumination").toDouble(-1);
			if(!f.contains("selfIllumination"))
				face.m_Glow = 0;
			else if(face.m_Glow < 0 || face.m_Glow > 1)
			{
				error = where + "has a bad \"selfIllumination\"; use a number from 0 to 1";
				return false;
			}
			if(f.contains("paint"))
			{
				face.m_Paint = QColor(f.value("paint").toString());
				if(!face.m_Paint.isValid())
				{
					error = where + "has a bad \"paint\" color; use \"#rrggbb\"";
					return false;
				}
			}
			for(int k=0; k<loop.size(); k++)
			{
				const int index = loop[k].toInt(-1);
				if(index < 0 || index >= verts.size() || face.m_V.contains(index))
				{
					error = where + "has a bad or repeated vertex index";
					return false;
				}
				face.m_V.append(index);
				used.insert(index);
			}

			const int n = face.m_V.size();
			AuPoint normal(0, 0, 0);
			for(int k=1; k+1<n; k++)
			{
				const AuPoint c = Cross(Sub(verts[face.m_V[k]], verts[face.m_V[0]]), Sub(verts[face.m_V[k+1]], verts[face.m_V[0]]));
				normal = AuPoint(normal.x + c.x, normal.y + c.y, normal.z + c.z);
				volume += Dot(verts[face.m_V[0]], Cross(verts[face.m_V[k]], verts[face.m_V[k+1]])) / 6;
			}
			const double len = Length(normal);
			if(len < c_MinEdge * c_MinEdge)
			{
				error = where + "has no area";
				return false;
			}
			normal = AuPoint(normal.x / len, normal.y / len, normal.z / len);
			for(int k=0; k<n; k++)
			{
				const AuPoint& a = verts[face.m_V[k]];
				const AuPoint& b = verts[face.m_V[(k+1)%n]];
				const AuPoint& c = verts[face.m_V[(k+2)%n]];
				if(std::fabs(Dot(normal, Sub(a, verts[face.m_V[0]]))) > c_FlatTolerance)
				{
					error = where + "is not flat";
					return false;
				}
				if(Dot(normal, Cross(Sub(b, a), Sub(c, b))) <= 0)
				{
					error = where + "is not convex";
					return false;
				}
				const quint64 key = (quint64(face.m_V[k]) << 32) | quint64(face.m_V[(k+1)%n]);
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
		QVector<AuAiWrapFace> wraps;
		for(int i=0; i<faces.size(); i++)
		{
			const AuPoint n = counterClockwise ? normals[i] : AuPoint(-normals[i].x, -normals[i].y, -normals[i].z);
			QVector<AuScPoint> p;
			for(int k=0; k<faces[i].m_V.size(); k++)
			{
				const AuPoint& v = verts[faces[i].m_V[k]];
				p.append(AuScPoint(v.x, v.y, v.z, 0, 0, n));
			}
			if(counterClockwise)
				std::reverse(p.begin(), p.end());
			AuScFace* face = p.size() == 3
					? static_cast<AuScFace*>(new AuScFaceTri(p[0], p[1], p[2]))
					: static_cast<AuScFace*>(new AuScFaceQuad(p[0], p[1], p[2], p[3]));
			if(type == "roomVoid")
				face->SetOpacity(c_VoidOpacity);	// Players never see voids, so they get no texture.
			else
				face->TextureUnwrap(quint8(faces[i].m_Texture), c_TextureSize, false, 0, AuMatrix4x4());
			if(type != "roomVoid" && faces[i].m_Paint.isValid())
				face->SetPaint(faces[i].m_Paint);
			if(type != "roomVoid" && faces[i].m_Glow > 0)
				face->SetSelfIllumination(float(faces[i].m_Glow));
			if(type != "roomVoid" && faces[i].m_Effect != EFF_None)
				face->SetEffect(SURFACE_EFFECT(faces[i].m_Effect));
			if(type != "roomVoid" && faces[i].m_Fit)
			{
				QVector<AuPoint> corners;
				for(int k=0; k<int(p.size()); k++)
					corners.append(p[k]);
				g_Fitted.append(corners);
			}
			if(g_WrapLong && (type == "hull" || (type == "room" && std::fabs(face->FaceNormal().z) < 0.9)))
			{
				QVector<AuPoint> corners;
				for(int k=0; k<int(p.size()); k++)
					corners.append(p[k]);
				AuAiWrapFace shape;
				shape.m_Corners = corners;
				shape.m_Normal = face->FaceNormal();
				wraps.append(shape);
			}
			list.AddFace(*face);
			delete face;
		}

		AddLongWraps(wraps, type == "room");
		if(type == "hull")
		{
			const QString ref = obj.value("ref").toString();
			if(hulls.contains(ref))
			{
				error = "reuses the \"ref\" of an earlier hull";
				return false;
			}
			AuScHull hull;
			hull.AddFaces(list);
			const quint16 id = AddPart(hull, obj, parts, error);
			if(id && !ref.isEmpty())
				hulls.insert(ref, id);
			return id;
		}
		if(type == "roomVoid")
		{
			AuScRoomVoid room;
			room.AddFaces(list);
			if(!SetGravity(room, obj, error))
				return false;
			const quint16 id = AddPart(room, obj, parts, error);
			const QString ref = obj.value("ref").toString();
			if(id && !ref.isEmpty())
				g_VoidRefs.insert(ref, id);
			return id;
		}
		if(type == "room")
		{
			const QString ref = obj.value("ref").toString();
			if(rooms.contains(ref))
			{
				error = "reuses the \"ref\" of an earlier room";
				return false;
			}
			AuScRoom roomMesh;
			roomMesh.AddFaces(list);
			const quint16 id = AddPart(roomMesh, obj, parts, error);
			if(id && !ref.isEmpty())
				rooms.insert(ref, id);
			return id;
		}
		AuScMesh mesh;
		mesh.AddFaces(list);
		return AddPart(mesh, obj, parts, error);
	}

	bool ReadPlacement(const QJsonObject& obj, AuPoint& at, AuPoint& look, QString& error)
	{
		if(!ReadPoint(obj.value("at"), at))
		{
			error = QString("needs \"at\", three numbers within +/-%1").arg(c_MaxCoordinate);
			return false;
		}
		look = AuPoint(0, 1, 0);
		if(obj.contains("look") && (!ReadPoint(obj.value("look"), look) || std::fabs(look.z) > c_MinEdge
				|| Length(look) < c_MinEdge))
		{
			error = "needs \"look\" to be a level direction, such as [0,1,0]";
			return false;
		}
		const double len = Length(look);
		look = AuPoint(look.x / len, look.y / len, 0);
		return true;
	}

	// If the file has rooms, a station spanning "lo" to "hi" has to stand on the floor of one, clear of other stations.
	bool CheckStationFloor(const AuScParts& parts, const AuPoint& at, const AuPoint& lo, const AuPoint& hi, QString& error)
	{
		bool anyVoid = false, onFloor = false;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			AuPoint min, max;
			if(((*pi)->IsConsole() || dynamic_cast<const AuScStation*>(*pi)) && (*pi)->ModelExtents(min, max)
					&& min.z > at.z - 1 && min.z < at.z + 5.5
					&& lo.x < max.x - c_MinEdge && hi.x > min.x + c_MinEdge
					&& lo.y < max.y - c_MinEdge && hi.y > min.y + c_MinEdge)
			{
				error = "overlaps another station or console";
				return false;
			}
			if(!(*pi)->IsRoomVoid() || (*pi)->AssociatedPartId() || !(*pi)->ModelExtents(min, max))
				continue;
			anyVoid = true;
			onFloor = onFloor || OverVoidFloor(**pi, lo, hi, at.z);
		}
		if(anyVoid && !onFloor)
		{
			error = QString("must stand on the floor of a room void listed before it: \"at\" z at the void's bottom "
					"or a raised level part of it, and the whole station, %1 x %2 ft, over that floor")
					.arg(hi.x - lo.x, 0, 'f', 1).arg(hi.y - lo.y, 0, 'f', 1);
			return false;
		}
		return true;
	}

	bool AddStation(const QJsonObject& obj, const AuPoint& look, const AuPoint& at, const AuPoint& corner1,
			const AuPoint& corner2, const AuMatrix4x4& screenPlane, AuScParts& parts, QString& error)
	{
		AuScStationHelm helm;
		AuScStationNavigator navigator;
		AuScStationCommand command;
		AuScStationFireControl weapon;
		AuScStationMedic medic;
		AuScStationTransporter transporter;
		AuScStationPowerRelay relay;
		AuScStation* part = 0;
		const QString station = obj.value("station").toString();
		if(station == "helm")
			part = &helm;
		else if(station == "navigator")
			part = &navigator;
		else if(station == "command")
			part = &command;
		else if(station == "weapon" && EquipWeapon(weapon, obj, error))
			part = &weapon;
		else if(station == "medic" && EquipMedic(medic, obj, error))
			part = &medic;
		else if(station == "transporter" && EquipTransporter(transporter, obj, error))
			part = &transporter;
		else if(station == "powerRelay")
			part = &relay;
		else
		{
			if(error.isEmpty())
				error = "needs \"station\": helm, navigator, command, weapon, medic, transporter or powerRelay";
			return false;
		}
		if(part == &helm && look.y < 1 - c_MinEdge)
		{
			error = "is a helm, which must face forward: \"look\": [0,1,0]";
			return false;
		}
		const AuPoint seat(at.x, at.y, at.z + AuStation::SeatHeight());
		part->MakeStation(AuScStation::Operator_Sit, seat, seat, corner1, corner2, screenPlane);
		const quint16 id = AddPart(*part, obj, parts, error);
		if(part == &weapon)
			return id && NoteWeapon(id, *parts.value(id), obj, error);
		return id;
	}

	// A desk station: a screen and operator position, with a desk shaped to carry the screen and a stool. The shapes
	// and offsets were measured from a desk station built by hand in the designer.
	bool ReadDeskStation(const QJsonObject& obj, AuScParts& parts, AuAiRoomRefs& rooms, AuAiRoomRefs& hulls, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		const AuPoint up(0, 0, 1);
		const AuPoint across = Cross(up, AuPoint(-look.x, -look.y, 0));
		const double reach = 3.2;			// From the operator to the back of the desk.
		const double deskHalf = 2, stoolHalf = 0.3, stoolHeight = 1.567;
		const double overhang = 0.12;		// The lip at the top back of the desk.
		const double screenHalf = 1.7;
		const double screenLow[2] = { 1.495, 1.713 }, screenHigh[2] = { 0.112, 3.004 };	// {depth, height}

		// A point "side" across, "depth" from the back of the desk toward the operator, "height" above the floor.
		auto local = [&](double side, double depth, double height)
		{
			const double ahead = reach - depth;
			return AuPoint(at.x + across.x * side + look.x * ahead, at.y + across.y * side + look.y * ahead, at.z + height);
		};

		AuPoint lo = local(-deskHalf, -overhang, 0), hi = lo;
		const AuPoint footprint[] = { local(deskHalf, -overhang, 0), local(-deskHalf, reach + stoolHalf, 0),
				local(deskHalf, reach + stoolHalf, 0) };
		for(int i=0; i<3; i++)
		{
			lo.x = std::min(lo.x, footprint[i].x);
			lo.y = std::min(lo.y, footprint[i].y);
			hi.x = std::max(hi.x, footprint[i].x);
			hi.y = std::max(hi.y, footprint[i].y);
		}
		if(!CheckStationFloor(parts, at, lo, hi, error))
			return false;

		// Extrudes pieces of an outline across the desk into one closed mesh.
		auto prism = [&](double halfWidth, const QVector<QPointF>& outline, const QVector<QVector<int> >& caps,
				const char* paint)
		{
			QJsonArray vertices, faces;
			const int n = outline.size();
			for(int end=0; end<2; end++)
				foreach(const QPointF& p, outline)
				{
					const AuPoint v = local(end ? halfWidth : -halfWidth, p.x(), p.y());
					vertices.append(QJsonArray({ double(v.x), double(v.y), double(v.z) }));
				}
			auto add = [&](const QVector<int>& loop)
			{
				QJsonArray v;
				foreach(int i, loop)
					v.prepend(i);		// Mesh faces are read counter-clockwise as seen from outside.
				QJsonObject f;
				f["v"] = v;
				f["paint"] = paint;
				faces.append(f);
			};
			foreach(const QVector<int>& cap, caps)
			{
				QVector<int> leftCap, rightCap;
				foreach(int i, cap)
				{
					leftCap.prepend(i);
					rightCap.append(i + n);
				}
				add(leftCap);
				add(rightCap);
			}
			for(int i=0; i<n; i++)
				add({ i, (i+1) % n, (i+1) % n + n, i + n });
			QJsonObject mesh;
			mesh["type"] = "mesh";
			mesh["group"] = obj.value("group");
			mesh["vertices"] = vertices;
			mesh["faces"] = faces;
			return ReadShape(mesh, parts, rooms, hulls, error);
		};

		// Desk side view as (depth, height): up the front, over the sloped top, down the back.
		if(!prism(deskHalf, { {0, 0}, {0.8, 0}, {0.8, 2.069}, {1.38, 1.528}, {1.5, 1.6}, {0, 3}, {-overhang, 2.928},
				{0, 2.816} }, { {0, 1, 2, 7}, {5, 6, 7}, {5, 7, 2}, {5, 2, 3, 4} }, "#969ba5"))
			return false;
		if(!prism(stoolHalf, { {reach - stoolHalf, 0}, {reach + stoolHalf, 0}, {reach + stoolHalf, stoolHeight},
				{reach - stoolHalf, stoolHeight} }, { {0, 1, 2, 3} }, "#d9b62b"))
			return false;

		// The screen lies just above the sloped top.
		const AuPoint low = local(0, screenLow[0], screenLow[1]), high = local(0, screenHigh[0], screenHigh[1]);
		AuPoint slope = Sub(high, low);
		const double halfLength = Length(slope) / 2;
		slope = AuPoint(slope.x / (halfLength*2), slope.y / (halfLength*2), slope.z / (halfLength*2));
		const AuPoint center((low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2);
		const AuPoint corner1 = local(-screenHalf, screenLow[0], screenLow[1]);
		const AuPoint corner2 = local(screenHalf, screenHigh[0], screenHigh[1]);
		const AuMatrix4x4 screenPlane(center, across, slope);
		return AddStation(obj, look, at, corner1, corner2, screenPlane, parts, error);
	}

	// True if a mesh face lies flat just behind "p", facing the same way as "normal".
	bool Backed(const AuScParts& parts, const AuPoint& p, const AuPoint& normal, bool orHull = false)
	{
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			if((*pi)->Type() != AuScPart::Part_Mesh && !(*pi)->IsRoomMesh() && !(orHull && (*pi)->IsHullMesh()))
				continue;
			AuScFaceList faces;
			(*pi)->Faces(faces);
			for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
			{
				const AuPoint n = (*fi)->FaceNormal();
				if(Dot(n, normal) < 0.99)
					continue;
				const AuPoint v0 = (*fi)->Vertex(0);
				const double gap = Dot(Sub(p, v0), n);
				if(gap < -c_FlatTolerance || gap > c_MaxScreenGap)
					continue;
				const AuPoint q(p.x - n.x*gap, p.y - n.y*gap, p.z - n.z*gap);
				int left = 0, right = 0;
				const int count = (*fi)->VertexCount();
				for(int k=0; k<count; k++)
				{
					const AuPoint a = (*fi)->Vertex(k), b = (*fi)->Vertex((k+1)%count);
					const double side = Dot(n, Cross(Sub(b, a), Sub(q, a)));
					left += side > 1e-4;
					right += side < -1e-4;
				}
				if(!left || !right)
					return true;
			}
		}
		return false;
	}

	// A desk station on furniture of the file's own design: the file gives the operator's seat and where the screen goes.
	bool ReadStation(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		const QJsonObject screen = obj.value("screen").toObject();
		AuPoint bottom, top;
		const double width = screen.value("width").toDouble(0);
		if(!ReadPoint(screen.value("bottom"), bottom) || !ReadPoint(screen.value("top"), top)
				|| width < 0.5 || width > 8)
		{
			error = "needs \"screen\": {\"bottom\": [x,y,z], \"top\": [x,y,z], \"width\": 0.5 to 8}, giving the middles "
					"of the screen's near and far edges";
			return false;
		}
		const AuPoint up(0, 0, 1);
		const AuPoint across = Cross(up, AuPoint(-look.x, -look.y, 0));
		AuPoint slope = Sub(top, bottom);
		const double length = Length(slope);
		if(length < 0.25 || length > 6)
		{
			error = "needs a screen 0.25 to 6 ft from bottom to top";
			return false;
		}
		slope = AuPoint(slope.x / length, slope.y / length, slope.z / length);
		if(std::fabs(Dot(slope, across)) > 0.02 || slope.z < -0.001 || Dot(slope, look) < -0.001)
		{
			error = "needs a screen square to \"look\", with \"top\" no lower and no nearer the operator than \"bottom\"";
			return false;
		}
		const AuPoint center((bottom.x + top.x) / 2, (bottom.y + top.y) / 2, (bottom.z + top.z) / 2);
		const AuPoint normal = Cross(across, slope);		// Toward the operator.
		const AuPoint offset = Sub(center, at);
		const double ahead = Dot(offset, look);
		if(ahead < 1 || ahead > 5 || std::fabs(Dot(offset, across)) > 1 || offset.z < 0.8 || offset.z > 5.5)
		{
			error = "needs the screen's middle 1 to 5 ft ahead of \"at\", no more than 1 ft to either side, "
					"and 0.8 to 5.5 ft above the floor";
			return false;
		}
		if(Dot(normal, Sub(AuPoint(at.x, at.y, at.z + c_SeatedEye), center)) <= 0)
		{
			error = "has a screen that the seated operator cannot see; tilt it or move it";
			return false;
		}
		// The screen has to lie on the furniture: test its middle and near each corner.
		for(int i=0; i<5; i++)
		{
			const double a = i ? (i & 1 ? 0.49 : -0.49) * width : 0, b = i ? (i > 2 ? 0.49 : -0.49) * length : 0;
			const AuPoint p(center.x + across.x*a + slope.x*b, center.y + across.y*a + slope.y*b,
					center.z + across.z*a + slope.z*b);
			if(!Backed(parts, p, normal))
			{
				error = QString("has a screen with nothing under it: list a mesh before the station with a flat face "
						"up to %1 ft behind the whole screen").arg(c_MaxScreenGap);
				return false;
			}
		}
		const double hw = width / 2, hl = length / 2;
		const AuPoint corner1(center.x - across.x*hw - slope.x*hl, center.y - across.y*hw - slope.y*hl,
				center.z - across.z*hw - slope.z*hl);
		const AuPoint corner2(center.x + across.x*hw + slope.x*hl, center.y + across.y*hw + slope.y*hl,
				center.z + across.z*hw + slope.z*hl);

		AuPoint lo(std::min(at.x, std::min(corner1.x, corner2.x)), std::min(at.y, std::min(corner1.y, corner2.y)), at.z);
		AuPoint hi(std::max(at.x, std::max(corner1.x, corner2.x)), std::max(at.y, std::max(corner1.y, corner2.y)), at.z);
		if(!CheckStationFloor(parts, at, lo, hi, error))
			return false;
		return AddStation(obj, look, at, corner1, corner2, AuMatrix4x4(center, across, slope), parts, error);
	}

	// A service panel flat on a wall, facing into a room.
	// An alert light may be any convex four-cornered shape. "corners" are on the surface, counter-clockwise as seen from
	// the front, starting bottom left. Sets "center", "width" and "height" to the upright rectangle around them.
	bool ReadAlertCorners(QJsonObject& obj, AuPoint corners[4], QString& error)
	{
		const QJsonArray list = obj.value("corners").toArray();
		AuPoint facing;
		bool good = list.size() == 4 && ReadPoint(obj.value("facing"), facing) && std::fabs(facing.z) <= c_MinEdge
				&& Length(facing) >= c_MinEdge;
		for(int i=0; good && i<4; i++)
			good = ReadPoint(list[i], corners[i]);
		if(good)
		{
			const double len = Length(facing);
			facing = AuPoint(facing.x / len, facing.y / len, 0);
			for(int i=0; good && i<4; i++)
			{
				const AuPoint a = Sub(corners[(i+1)%4], corners[i]), b = Sub(corners[(i+2)%4], corners[(i+1)%4]);
				good = std::fabs(Dot(Sub(corners[i], corners[0]), facing)) <= c_FlatTolerance
						&& Length(a) >= c_MinEdge && Dot(Cross(a, b), facing) > 1e-4;
			}
		}
		if(!good)
		{
			error = "needs a level \"facing\" and four \"corners\" of a flat convex shape, counter-clockwise from the front";
			return false;
		}
		const AuPoint across = Cross(AuPoint(0, 0, 1), facing);
		double left = 0, right = 0, low = 0, high = 0;
		for(int i=1; i<4; i++)
		{
			const AuPoint d = Sub(corners[i], corners[0]);
			left = std::min(left, double(Dot(d, across)));
			right = std::max(right, double(Dot(d, across)));
			low = std::min(low, double(d.z));
			high = std::max(high, double(d.z));
		}
		const double mid = (left + right) / 2;
		obj.insert("center", QJsonArray() << corners[0].x + across.x*mid << corners[0].y + across.y*mid
				<< corners[0].z + (low + high) / 2);
		obj.insert("width", right - left);
		obj.insert("height", high - low);
		return true;
	}

	bool ReadPanel(const QJsonObject& given, AuScParts& parts, QString& error)
	{
		QJsonObject obj = given;
		AuPoint corners[4];
		const bool shaped = obj.value("type").toString() == "statusPanel" && obj.value("panel").toString() == "alert"
				&& obj.contains("corners");
		if(shaped && !ReadAlertCorners(obj, corners, error))
			return false;
		AuPoint wall, facing;
		if(!ReadPoint(obj.value("center"), wall) || !ReadPoint(obj.value("facing"), facing)
				|| std::fabs(facing.z) > c_MinEdge || Length(facing) < c_MinEdge)
		{
			error = "needs \"center\", a point on a wall, and \"facing\", a level direction out of that wall";
			return false;
		}
		const double len = Length(facing);
		facing = AuPoint(facing.x / len, facing.y / len, 0);
		const bool status = obj.value("type").toString() == "statusPanel";
		const QString shown = obj.value("panel").toString();
		const bool map = status && shown == "worldMap";
		// The mission display's picture is four times as wide as it is tall.
		const bool mission4 = status && shown == "mission";
		const bool light = status && shown == "alert";
		const double width = obj.value("width").toDouble(map || mission4 ? 8 : 3);
		const double height = obj.value("height").toDouble(mission4 ? width / 4 : map ? 4 : status ? 2 : 3);
		const double smallest = light ? 0.1 : 0.5, largest = light ? 60 : status ? 16 : 6;
		if(width < smallest - 1e-6 || width > largest || height < smallest - 1e-6 || height > largest)
		{
			error = QString("needs \"width\" and \"height\" of %1 to %2 ft").arg(smallest).arg(largest);
			return false;
		}

		AuScPanelManeuverDrive maneuver;
		AuScPanelPowerPlant power;
		AuScPanelCapacitor capacitor;
		AuScPanelLifeSupport life;
		AuScPanelFTLDrive ftl;
		AuScPanelSensor sensor;
		AuScPanelShield shield;
		AuScPanelWeapon weapon;
		AuScStatusAlert alert;
		AuScStatusLifeSupport air;
		AuScStatusMission mission;
		AuScStatusWorldMap worldMap;
		AuScScreen* panel = 0;
		const QString system = obj.value("system").toString();
		if(status)
		{
			if(shown == "alert")
				panel = &alert;
			else if(shown == "lifeSupport")
			{
				const quint16 room = g_VoidRefs.value(obj.value("room").toString());
				if(!room || parts.value(room)->GroupName().isEmpty())
				{
					error = "needs \"room\", the \"ref\" of a room void listed before it that has a \"group\"";
					return false;
				}
				air.SetAssociatedPart(room, 0);
				panel = &air;
			}
			else if(shown == "mission")
				panel = &mission;
			else if(map)
				panel = &worldMap;
			else
			{
				error = "needs \"panel\": alert, lifeSupport, mission or worldMap";
				return false;
			}
		}
		else if(system == "maneuverDrive")
			panel = &maneuver;
		else if(system == "powerPlant")
			panel = &power;
		else if(system == "capacitor")
			panel = &capacitor;
		else if(system == "lifeSupport")
			panel = &life;
		else if(system == "sensor")
			panel = &sensor;
		else if(system == "shield")
			panel = &shield;
		else if(system == "ftlDrive")
		{
			// The panel serves the drive of an engineer console listed earlier.
			quint16 engineer = 0;
			for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
				if((*pi)->Type() == AuScPart::Part_ConsoleEngineer)
					engineer = pi.key();
			if(!engineer)
			{
				error = "needs an engineer console listed before it";
				return false;
			}
			ftl.SetAssociatedPart(engineer, 0);
			panel = &ftl;
		}
		else if(system == "weapon")
		{
			const quint16 station = g_WeaponRefs.value(obj.value("station").toString());
			if(!station)
			{
				error = "needs \"station\", the \"ref\" of a weapon station listed before it";
				return false;
			}
			weapon.SetAssociatedPart(station, 0);
			panel = &weapon;
		}
		else
		{
			error = "needs \"system\": ftlDrive, weapon, maneuverDrive, powerPlant, capacitor, lifeSupport, sensor or shield";
			return false;
		}

		const AuPoint up(0, 0, 1);
		const AuPoint across = Cross(up, facing);
		const AuPoint center(wall.x + facing.x*c_PanelLift, wall.y + facing.y*c_PanelLift, wall.z);
		for(int i=0; i<5; i++)
		{
			const double a = i ? (i & 1 ? 0.49 : -0.49) * width : 0, b = i ? (i > 2 ? 0.49 : -0.49) * height : 0;
			if(!Backed(parts, AuPoint(center.x + across.x*a, center.y + across.y*a, center.z + b), facing))
			{
				error = "is not wholly on a wall: \"center\" must be on a room or mesh face listed earlier, facing "
						"\"facing\", clear of doorways, windows and edges";
				return false;
			}
		}

		const AuPoint corner1(center.x - across.x*width/2, center.y - across.y*width/2, center.z - height/2);
		const AuPoint corner2(center.x + across.x*width/2, center.y + across.y*width/2, center.z + height/2);
		// The space in front of the panel, where someone stands to use it.
		const AuPoint front(center.x + facing.x*c_PanelStandOff, center.y + facing.y*c_PanelStandOff, center.z);
		const AuPoint lo(std::min(corner1.x, std::min(corner2.x, front.x)), std::min(corner1.y, std::min(corner2.y, front.y)),
				corner1.z);
		const AuPoint hi(std::max(corner1.x, std::max(corner2.x, front.x)), std::max(corner1.y, std::max(corner2.y, front.y)),
				corner2.z);
		bool anyVoid = false, inVoid = false;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			AuPoint min, max;
			if(!FaceExtents(**pi, min, max))
				continue;
			const bool overlaps = lo.x < max.x - c_MinEdge && hi.x > min.x + c_MinEdge && lo.y < max.y - c_MinEdge
					&& hi.y > min.y + c_MinEdge && lo.z < max.z - c_MinEdge && hi.z > min.z + c_MinEdge;
			if(overlaps && ((*pi)->IsDoor() || (*pi)->IsConsole() || dynamic_cast<const AuScScreen*>(*pi)))
			{
				error = "is in front of or behind a door, station or other panel";
				return false;
			}
			if(!(*pi)->IsRoomVoid() || (*pi)->AssociatedPartId())
				continue;
			anyVoid = true;
			inVoid = inVoid || (front.x > min.x && front.x < max.x && front.y > min.y && front.y < max.y
					&& front.z > min.z && front.z < max.z);
		}
		if(anyVoid && !inVoid)
		{
			error = QString("needs a room void %1 ft in front of it, so someone can stand there").arg(c_PanelStandOff);
			return false;
		}
		panel->MakeScreen(corner1, corner2, AuMatrix4x4(center, across, up));
		if(shaped)
		{
			// The designer winds faces clockwise as seen from the front.
			const int order[4] = {0, 3, 2, 1};
			const float u[4] = {0, 0, 1, 1}, v[4] = {0, 1, 1, 0};
			AuPoint facing;
			ReadPoint(obj.value("facing"), facing);
			const double len = Length(facing);
			facing = AuPoint(facing.x / len, facing.y / len, 0);
			AuScPoint q[4];
			for(int i=0; i<4; i++)
			{
				const AuPoint& c = corners[order[i]];
				q[i] = AuScPoint(c.x + facing.x*c_PanelLift, c.y + facing.y*c_PanelLift, c.z, u[i], v[i], facing);
			}
			AuScFaceList face;
			face.append(new AuScFaceQuad(q[0], q[1], q[2], q[3]));
			panel->SetFaces(face);
		}
		return AddPart(*panel, obj, parts, error);
	}

	// A berth is a flat marker that someone lies on. It has no shape of its own; a file draws any bed as a mesh.
	bool ReadBerth(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		AuScBerthCapt captain;
		AuScBerthOfficer officer;
		AuScBerthCrew crew;
		AuScBerthPassenger passenger;
		AuScBerthTroop troop;
		AuScBerth* berth = 0;
		const QString kind = obj.value("berth").toString();
		if(kind == "captain")
			berth = &captain;
		else if(kind == "officer")
			berth = &officer;
		else if(kind == "crew")
			berth = &crew;
		else if(kind == "passenger")
			berth = &passenger;
		else if(kind == "troop")
			berth = &troop;
		else
		{
			error = "needs \"berth\": captain, officer, crew, passenger or troop";
			return false;
		}
		berth->MakeIcon(at, float(std::atan2(-look.x, look.y)), AuMatrix4x4());
		AuPoint lo, hi;
		if(!berth->ModelExtents(lo, hi))
		{
			error = "could not be made";
			return false;
		}
		bool anyVoid = false, inVoid = false;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			AuPoint min, max;
			if(!(*pi)->ModelExtents(min, max))
				continue;
			const bool across = lo.x < max.x - c_MinEdge && hi.x > min.x + c_MinEdge && lo.y < max.y - c_MinEdge
					&& hi.y > min.y + c_MinEdge;
			if(across && (*pi)->IsBerth() && std::fabs(min.z - at.z) < c_BunkSpacing)
			{
				error = QString("overlaps another berth; stacked bunks need %1 ft between them").arg(c_BunkSpacing);
				return false;
			}
			if(!(*pi)->IsRoomVoid() || (*pi)->AssociatedPartId())
				continue;
			anyVoid = true;
			inVoid = inVoid || (lo.x > min.x - c_MinEdge && hi.x < max.x + c_MinEdge && lo.y > min.y - c_MinEdge
					&& hi.y < max.y + c_MinEdge && at.z > min.z - c_MinEdge && at.z < max.z - 1);
		}
		if(anyVoid && !inVoid)
		{
			error = QString("must lie wholly inside a room void listed before it, %1 x %2 ft")
					.arg(hi.x - lo.x, 0, 'f', 1).arg(hi.y - lo.y, 0, 'f', 1);
			return false;
		}
		const quint16 id = AddPart(*berth, obj, parts, error);
		const QString ref = obj.value("ref").toString();
		if(id && !ref.isEmpty())
			g_BerthRefs.insert(ref, id);
		return id;
	}

	// A flat marker (troop post or pod bay) that must lie wholly inside a room void.
	bool AddMarker(AuScIcon& icon, const QJsonObject& obj, const AuPoint& at, const AuPoint& look, AuScParts& parts,
			QString& error)
	{
		icon.MakeIcon(at, float(std::atan2(-look.x, look.y)), AuMatrix4x4());
		AuPoint lo, hi;
		if(!icon.ModelExtents(lo, hi))
		{
			error = "could not be made";
			return false;
		}
		bool anyVoid = false, inVoid = false;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			AuPoint min, max;
			if(!(*pi)->IsRoomVoid() || (*pi)->AssociatedPartId() || !(*pi)->ModelExtents(min, max))
				continue;
			anyVoid = true;
			inVoid = inVoid || (lo.x > min.x - c_MinEdge && hi.x < max.x + c_MinEdge && lo.y > min.y - c_MinEdge
					&& hi.y < max.y + c_MinEdge && at.z > min.z - c_MinEdge && at.z < max.z - 1);
		}
		if(anyVoid && !inVoid)
		{
			error = QString("must lie wholly inside a room void listed before it, %1 x %2 ft")
					.arg(hi.x - lo.x, 0, 'f', 1).arg(hi.y - lo.y, 0, 'f', 1);
			return false;
		}
		return AddPart(icon, obj, parts, error);
	}

	bool ReadTroopPost(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		const QString stance = obj.value("stance").toString("stand");
		if(stance != "stand" && stance != "sit")
		{
			error = "needs \"stance\": stand or sit";
			return false;
		}
		AuScTroopPost post;
		post.SetPosition(stance == "sit" ? AuScPost::Occupant_Sit : AuScPost::Occupant_Stand);
		return AddMarker(post, obj, at, look, parts, error);
	}

	bool ReadPodBay(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		AuScPodBay pod;
		return AddMarker(pod, obj, at, look, parts, error);
	}

	// The faces of a turret's "base" or "gun", given like a mesh's "vertices" and "faces".
	bool ReadTurretMesh(const QJsonObject& obj, const char* name, AuScFaceList& faces, QString& error)
	{
		QJsonObject mesh = obj.value(name).toObject();
		mesh["type"] = "mesh";
		AuScParts scratch;
		AuAiRoomRefs rooms, hulls;
		QString why;
		if(!ReadShape(mesh, scratch, rooms, hulls, why) || scratch.empty())
		{
			error = QString("\"%1\" %2").arg(name).arg(why.isEmpty() ? QString("needs \"vertices\" and \"faces\"") : why);
			return false;
		}
		(*scratch.cbegin())->Faces(faces);
		return true;
	}

	// A turret outside the hull, worked from a gunner's screen on a wall inside.
	bool ReadTurret(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const QString weapon = obj.value("weapon").toString("energy");
		COMMODITYID module;
		if(weapon == "energy")
			module = CID_EnergyWeaponTurretModule;
		else if(weapon == "ballistic")
			module = CID_BallisticWeaponTurretModule;
		else if(weapon == "launcher")
			module = CID_WeaponLauncherTurretModule;
		else
		{
			error = "needs \"weapon\": energy, ballistic or launcher";
			return false;
		}
		AuPoint pivot, gunPivot, muzzle, sight;
		if(!ReadPoint(obj.value("pivot"), pivot) || !ReadPoint(obj.value("gunPivot"), gunPivot)
				|| !ReadPoint(obj.value("muzzle"), muzzle) || !ReadPoint(obj.value("sight"), sight))
		{
			error = "needs \"pivot\", \"gunPivot\", \"muzzle\" and \"sight\", each three numbers";
			return false;
		}
		AuScFaceList base, gun;
		if(!ReadTurretMesh(obj, "base", base, error) || !ReadTurretMesh(obj, "gun", gun, error))
			return false;

		const QJsonObject gunner = obj.value("gunner").toObject();
		AuPoint at, wall, facing;
		if(!ReadPoint(gunner.value("at"), at) || !ReadPoint(gunner.value("screen"), wall)
				|| !ReadPoint(gunner.value("facing"), facing) || std::fabs(facing.z) > c_MinEdge || Length(facing) < c_MinEdge)
		{
			error = "needs \"gunner\": {\"at\": seat on the floor, \"screen\": a point on a wall, \"facing\": out of that wall}";
			return false;
		}
		const double len = Length(facing);
		facing = AuPoint(facing.x / len, facing.y / len, 0);
		const double width = gunner.value("width").toDouble(3), height = gunner.value("height").toDouble(2);
		const AuPoint up(0, 0, 1);
		const AuPoint across = Cross(up, facing);
		const AuPoint center(wall.x + facing.x*c_PanelLift, wall.y + facing.y*c_PanelLift, wall.z);
		const double ahead = -Dot(Sub(center, at), facing);
		if(width < 0.5 || width > 6 || height < 0.5 || height > 4 || ahead < 1 || ahead > 5
				|| std::fabs(Dot(Sub(center, at), across)) > 1)
		{
			error = "needs a gunner's screen 1 to 5 ft in front of the seat, 0.5 to 6 ft wide and 0.5 to 4 ft high";
			return false;
		}
		for(int i=0; i<5; i++)
		{
			const double a = i ? (i & 1 ? 0.49 : -0.49) * width : 0, b = i ? (i > 2 ? 0.49 : -0.49) * height : 0;
			if(!Backed(parts, AuPoint(center.x + across.x*a, center.y + across.y*a, center.z + b), facing))
			{
				error = "has a gunner's screen that is not wholly on a wall listed earlier";
				return false;
			}
		}
		const AuPoint corner1(center.x - across.x*width/2, center.y - across.y*width/2, center.z - height/2);
		const AuPoint corner2(center.x + across.x*width/2, center.y + across.y*width/2, center.z + height/2);
		// Only the seat needs floor: the screen is on the wall, which is outside the room void.
		if(!CheckStationFloor(parts, at, AuPoint(at.x - 0.6, at.y - 0.6, at.z), AuPoint(at.x + 0.6, at.y + 0.6, at.z), error))
			return false;

		AuScTurret turret;
		turret.AddFaces(base);
		turret.AddState(AuScTurret::Gun);		// Also makes it the current state.
		turret.AddFaces(gun);
		turret.SetState(AuScTurret::Base);
		turret.SetBasePivot(pivot);
		turret.SetBaseAxis(up);
		turret.SetGunPivot(gunPivot);
		turret.SetGunAxis(AuPoint(1, 0, 0));	// The gun points at the bow and elevates about the beam axis.
		turret.SetGunEmitLoc(muzzle);
		turret.SetGunEmitVec(AuPoint(0, 1, 0));
		turret.SetGunSightLoc(sight);
		const AuPoint seat(at.x, at.y, at.z + AuStation::SeatHeight());
		const AuPoint toward(seat.x - facing.x*FeetPerMeter(), seat.y - facing.y*FeetPerMeter(), seat.z);
		turret.MakeScreen(corner1, corner2, AuMatrix4x4(center, across, up));
		turret.SetGunner(AuScTurret::Gunner_Sit, seat, toward);
		turret.SetModule(module);
		return AddPart(turret, obj, parts, error);
	}

	// One of the designer's decals, flat on a surface. The game fills in the name or flag.
	bool ReadDecal(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint wall, facing;
		if(!ReadPoint(obj.value("center"), wall) || !ReadPoint(obj.value("facing"), facing)
				|| std::fabs(facing.z) > c_MinEdge || Length(facing) < c_MinEdge)
		{
			error = "needs \"center\", a point on a surface, and \"facing\", a level direction out of it";
			return false;
		}
		const double len = Length(facing);
		facing = AuPoint(facing.x / len, facing.y / len, 0);
		const double width = obj.value("width").toDouble(0), height = obj.value("height").toDouble(0);
		if(width < 0.5 || width > 60 || height < 0.25 || height > 30)
		{
			error = "needs \"width\" of 0.5 to 60 ft and \"height\" of 0.25 to 30 ft";
			return false;
		}
		AuScShipName shipName;
		AuScEmpireName empireName;
		AuScEmpireFlag empireFlag;
		AuScCaptName captainName;
		AuScScreen* decal = 0;
		const QString kind = obj.value("decal").toString();
		if(kind == "shipName")
			decal = &shipName;
		else if(kind == "empireName")
			decal = &empireName;
		else if(kind == "empireFlag")
			decal = &empireFlag;
		else if(kind == "captainName")
			decal = &captainName;
		else
		{
			error = "needs \"decal\": shipName, empireName, empireFlag or captainName";
			return false;
		}
		const AuPoint up(0, 0, 1);
		const AuPoint across = Cross(up, facing);
		const AuPoint center(wall.x + facing.x*c_PanelLift, wall.y + facing.y*c_PanelLift, wall.z);
		for(int i=0; i<5; i++)
		{
			const double a = i ? (i & 1 ? 0.49 : -0.49) * width : 0, b = i ? (i > 2 ? 0.49 : -0.49) * height : 0;
			if(!Backed(parts, AuPoint(center.x + across.x*a, center.y + across.y*a, center.z + b), facing, true))
			{
				error = "is not wholly on one flat surface listed earlier, clear of openings and edges";
				return false;
			}
		}
		const AuPoint corner1(center.x - across.x*width/2, center.y - across.y*width/2, center.z - height/2);
		const AuPoint corner2(center.x + across.x*width/2, center.y + across.y*width/2, center.z + height/2);
		decal->MakeScreen(corner1, corner2, AuMatrix4x4(center, across, up));
		decal->FlattenVertices();
		return AddPart(*decal, obj, parts, error);
	}

	bool ReadColor(const QJsonObject& obj, const char* fallback, QColor& color, QString& error)
	{
		color = QColor(obj.value("color").toString(fallback));
		if(!color.isValid())
			error = "has a bad \"color\"; use \"#rrggbb\"";
		return color.isValid();
	}

	// An exterior lamp, shaped like a mesh: a navigation light, a strobe, a rotating beacon or a plain lamp.
	bool ReadLens(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		QColor color;
		AuScFaceList faces;
		QJsonObject wrapper;
		wrapper["shape"] = obj;
		if(!ReadColor(obj, "#ffffff", color, error) || !ReadTurretMesh(wrapper, "shape", faces, error))
			return false;
		const QString kind = obj.value("lens").toString();
		if(kind == "nav")
		{
			AuScNavLightLens lens;
			lens.SetColor(color);
			lens.AddFaces(faces);
			return AddPart(lens, obj, parts, error);
		}
		if(kind == "strobe")
		{
			AuScStrobeLens lens;
			lens.SetColor(color);
			lens.AddFaces(faces);
			return AddPart(lens, obj, parts, error);
		}
		if(kind == "beacon")
		{
			AuScRotatingBeaconLens lens;
			lens.SetColor(color);
			lens.SetLightRotationAxis(AuPoint(0, 0, 1));
			lens.AddFaces(faces);
			return AddPart(lens, obj, parts, error);
		}
		if(kind == "light")
		{
			AuScLightLens lens;
			lens.AddFaces(faces);
			lens.SetLightColor(color);
			return AddPart(lens, obj, parts, error);
		}
		error = "needs \"lens\": nav, strobe, beacon or light";
		return false;
	}

	// A light source: shines all ways, or as a spot toward "aim".
	bool ReadLight(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at;
		QColor color;
		if(!ReadPoint(obj.value("at"), at))
		{
			error = "needs \"at\", three numbers";
			return false;
		}
		if(!ReadColor(obj, "#fff1e0", color, error))
			return false;
		const double range = obj.value("range").toDouble(33);
		if(range < 3 || range > 700)
		{
			error = "needs \"range\" of 3 to 700 ft";
			return false;
		}
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); pi++)
		{
			if((*pi)->Type() == AuScPart::Part_LightBulb)
			{
				error = "is a second light; a design holds only one. Use \"lens\" parts for other lamps";
				return false;
			}
		}
		const bool spot = obj.contains("aim");
		AuScLightBulb bulb;
		// Outer and inner cones of 60 and 20 degrees, as the designer's own spot lights have.
		bulb.SetLight(color, 0.005f, float(1 / (range * range)), spot ? 0.5f : -1.f, spot ? 0.939692621f : -1.f);
		if(spot)
		{
			AuPoint aim;
			if(!ReadPoint(obj.value("aim"), aim) || Length(Cross(AuPoint(0, 0, 1), aim)) < c_MinEdge)
			{
				error = "needs \"aim\" to be a direction that is not straight up or down";
				return false;
			}
			const double len = Length(aim);
			const AuPoint x(aim.x / len, aim.y / len, aim.z / len);
			AuPoint y = Cross(AuPoint(0, 0, 1), x);
			const double ylen = Length(y);
			y = AuPoint(y.x / ylen, y.y / ylen, y.z / ylen);
			AuMatrix4x4 plane(at, x, y);
			plane.RotateZ(-PI/2);
			bulb.MakeIcon(plane);
		}
		else
			bulb.MakeIcon(at, 0, AuMatrix4x4());
		return AddPart(bulb, obj, parts, error);
	}

	// Where an exhaust trail comes from.
	bool ReadContrail(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at;
		if(!ReadPoint(obj.value("at"), at))
		{
			error = "needs \"at\", three numbers";
			return false;
		}
		AuScContrailEmitter emitter;
		emitter.MakeIcon(at, 0, AuMatrix4x4());
		return AddPart(emitter, obj, parts, error);
	}

	// "palette": {"3": {"library": "Wall Metal"}, "4": {"name": "deck", "png": base64}}, keyed by face texture number.
	bool ReadPalette(const QJsonObject& obj, QHash<int, AuDesignTex>& textures, QString& error)
	{
		auto plain = [](const QString& s)
		{
			return s.toLower().remove(' ').remove('-').remove('_');
		};
		for(QJsonObject::const_iterator it = obj.constBegin(); it != obj.constEnd(); ++it)
		{
			bool number;
			const int slot = it.key().toInt(&number);
			const QJsonObject entry = it.value().toObject();
			AuDesignTex tex;
			if(number && slot >= 0 && slot <= 14 && entry.contains("png"))
			{
				QImage image;
				if(image.loadFromData(QByteArray::fromBase64(entry.value("png").toString().toLatin1()), "PNG")
						&& image.width() <= AuDesignTex::MaxImageDimension()
						&& image.height() <= AuDesignTex::MaxImageDimension())
				{
					tex.SetImage(entry.value("name").toString("ai texture"), image);
					textures.insert(slot, tex);
					continue;
				}
			}
			else if(number && slot >= 0 && slot <= 14)
			{
				const QString wanted = plain(entry.value("library").toString());
				quint16 found = 0;
				for(quint16 id=1; id<=AuTextureLibItem::LibraryTextureCount() && !found; id++)
					if(plain(AuTextureLibItem::LibraryTextureName(id)) == wanted)
						found = id;
				if(found)
				{
					tex.SetTexLibId(found);
					textures.insert(slot, tex);
					continue;
				}
			}
			error = QString("\"palette\" entry %1 needs a slot from 0 to 14 with a \"library\" texture name, or a "
					"base64 \"png\" no larger than 256 x 256.").arg(it.key());
			return false;
		}
		return true;
	}

	const double c_PathSnap = 2;	// Feet within which a walk path end is taken to mean a doorway's path end.

	// The game routes crew along walk paths that meet end to end exactly. Each door brings its own path through the
	// doorway, so ends written close to those are moved onto them, and then every path must belong to one network.
	// A box given as "min" and "max", or any closed solid given as "vertices" and "faces", read as a "kind" part.
	bool ReadSolidFaces(const QJsonObject& obj, const char* kind, AuScFaceList& faces, QString& error)
	{
		if(!obj.contains("vertices"))
		{
			AuPoint lo, hi;
			if(!ReadPoint(obj.value("min"), lo) || !ReadPoint(obj.value("max"), hi) || hi.x - lo.x < c_MinEdge
					|| hi.y - lo.y < c_MinEdge || hi.z - lo.z < c_MinEdge)
			{
				error = "needs \"min\" and \"max\" of a box, or \"vertices\" and \"faces\"";
				return false;
			}
			faces = Box(lo, hi);
			return true;
		}
		QJsonObject shape(obj);
		shape.insert("type", QString(kind));
		shape.remove("ref");
		AuScParts temp;
		AuAiRoomRefs rooms, hulls;
		if(!ReadShape(shape, temp, rooms, hulls, error))
			return false;
		temp.cbegin().value()->Faces(faces);
		return true;
	}

	// Associates a part with the open or closed state of the door or hatch named by "door".
	bool LinkToDoor(AuScPart& part, const QJsonObject& obj, QString& error)
	{
		if(!obj.contains("door"))
			return true;
		const quint16 id = g_DoorRefs.value(obj.value("door").toString());
		const QString when = obj.value("when").toString("open");
		if(!id || (when != "open" && when != "closed"))
		{
			error = "needs \"door\" to be the \"ref\" of a door or hatch listed before it, and \"when\" open or closed";
			return false;
		}
		part.SetAssociatedPart(id, when == "open" ? AuScDoor::Open : AuScDoor::Closed);
		return true;
	}

	bool ReadBarrier(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuScFaceList faces;
		if(!ReadSolidFaces(obj, "hull", faces, error))
			return false;
		const double opacity = obj.value("opacity").toDouble(0.25);
		if(opacity < 0 || opacity > 1)
		{
			error = "needs \"opacity\" from 0 to 1";
			return false;
		}
		const QColor color(obj.value("color").toString("#5fb4ff"));
		if(!color.isValid())
		{
			error = "has a bad \"color\"";
			return false;
		}
		faces.SetOpacity(float(opacity));
		AuScBarrier barrier;
		barrier.AddFaces(faces);
		AuScFaceList own;
		barrier.Faces(own);
		for(AuScFaceList::iterator fi = own.begin(); fi != own.end(); ++fi)
			(*fi)->SetPaint(color);
		barrier.SetFaces(own);
		return LinkToDoor(barrier, obj, error) && AddPart(barrier, obj, parts, error);
	}

	bool ReadHullVoid(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuScFaceList faces;
		if(!ReadSolidFaces(obj, "roomVoid", faces, error))
			return false;
		faces.SetOpacity(c_VoidOpacity);
		AuScHullVoid hole;
		hole.AddFaces(faces);
		return LinkToDoor(hole, obj, error) && AddPart(hole, obj, parts, error);
	}

	// A door lying flat between the ceiling of one room and the floor of the room above.
	bool ReadHatch(const QJsonObject& obj, AuScParts& parts, const AuAiRoomRefs& rooms, QString& error)
	{
		const QJsonArray walls = obj.value("walls").toArray();
		const quint16 below = rooms.value(walls.at(0).toString());
		const quint16 above = rooms.value(walls.at(1).toString());
		AuPoint lo, hi;
		if(walls.size() != 2 || !below || !above || below == above || !ReadPoint(obj.value("min"), lo)
				|| !ReadPoint(obj.value("max"), hi) || hi.x - lo.x < 3 || hi.y - lo.y < 3 || hi.z - lo.z < c_MinEdge
				|| hi.z - lo.z > c_MaxDoorThickness)
		{
			error = "needs \"walls\" naming the room below and the room above, and \"min\" and \"max\" of a box at least "
					"3 x 3 ft that passes through the ceiling of one and the floor of the other";
			return false;
		}
		if(!ClearOfPresent(parts, lo, hi, error))
			return false;
		AuScDoorJig jig;
		jig.AddFaces(Box(lo, hi));
		const quint16 jigId = AddPart(jig, obj, parts, error);
		if(!jigId)
			return false;
		AuScSelection selection;
		selection.insert(below, AuScSelectInfo());
		selection.insert(above, AuScSelectInfo());
		selection.insert(jigId, AuScSelectInfo());
		AuScParts added, changed, deleted;
		const bool cut = parts.JigCutParts(AuId(), selection, added, changed, deleted);
		parts.DeletePart(jigId, deleted);
		quint16 doorId = 0;
		if(cut)
			for(AuScParts::const_iterator pi = added.cbegin(); pi != added.cend(); ++pi)
				if((*pi)->IsDoor())
					doorId = pi.key();
		if(!doorId || !changed.contains(below) || !changed.contains(above))
		{
			error = "could not be cut; the box must pass completely through both the ceiling and the floor";
			return false;
		}
		// One switch for each deck, where a player clicks to work the hatch. By default over and under its middle.
		AuPoint upper((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, hi.z), lower(upper.x, upper.y, lo.z - 4);
		if(obj.contains("switches"))
		{
			const QJsonArray at = obj.value("switches").toArray();
			if(at.size() != 2 || !ReadPoint(at[0], upper) || !ReadPoint(at[1], lower))
			{
				error = "needs \"switches\" to be two points: one for the deck above and one for the deck below";
				return false;
			}
		}
		parts.value(doorId)->SetDoorOpLocs(upper, lower);
		if(obj.contains("texture"))
		{
			const int slot = obj.value("texture").toInt(-1);
			if(slot < 0 || slot > 14)
			{
				error = "has a texture slot outside 0 to 14";
				return false;
			}
			g_DoorTextures.insert(doorId, slot);
		}
		parts.value(doorId)->SetState(AuScDoor::Closed);
		parts.value(doorId)->SetGroupName(obj.value("group").toString().left(64));
		parts.value(doorId)->SetDoorProperties(obj.value("automatic").toBool(false) ? Qt::Checked : Qt::Unchecked,
				Qt::PartiallyChecked, Qt::PartiallyChecked, Qt::PartiallyChecked, Qt::PartiallyChecked);
		NoteDoorRef(obj, doorId);
		AuScFaceList faces = Box(AuPoint(lo.x + 0.25, lo.y + 0.25, lo.z - 1), AuPoint(hi.x - 0.25, hi.y - 0.25, hi.z + 0.2));
		faces.SetOpacity(c_VoidOpacity);
		AuScRoomVoid passage;
		passage.AddFaces(faces);
		if(!SetGravity(passage, obj, error))
			return false;
		passage.SetAssociatedPart(doorId, AuScDoor::Open);
		return AddPart(passage, obj, parts, error);
	}

	// Gives a lift one more stop: the car moved by the stop's "offset" from where it was drawn, a landing door cut where
	// the car's opening "lo".."hi" then comes, and that door's void and walk path.
	bool AddLiftStop(const QJsonObject& obj, const QJsonObject& stop, AuScParts& parts, const AuAiRoomRefs& rooms,
			quint16 liftId, const AuPoint& lo, const AuPoint& hi, quint16& pathId, QString& error)
	{
		const bool throughX = hi.x - lo.x < hi.y - lo.y;
		const double thickness = throughX ? hi.x - lo.x : hi.y - lo.y;
		const QString name = stop.value("name").toString();
		const quint16 landing = rooms.value(stop.value("landing").toString());
		AuPoint offset;
		if(name.isEmpty() || name.size() > 32 || !landing || !ReadPoint(stop.value("offset"), offset))
		{
			error = "needs each stop to have a \"name\", an \"offset\" from where the car was drawn and a \"landing\" room";
			return false;
		}
		AuScLift* lift = static_cast<AuScLift*>(parts.value(liftId));
		if(!lift->AddStop(name) || lift->StopNames().count(name) != 1)
		{
			error = "has two stops with the same name, or a name the designer rejects";
			return false;
		}
		lift->SetStop(name);
		AuMatrix4x4 move;
		move.Translate(offset);
		lift->TransformLiftStop(move);

		const AuPoint at(lo + offset), to(hi + offset);
		if(!HasLevel(*parts.value(landing), at.z))
		{
			error = QString("needs the landing floor of stop \"%1\" level with the bottom of the door").arg(name);
			return false;
		}
		if(!ClearOfPresent(parts, at, to, error))
			return false;
		AuPoint roomMin, roomMax;
		parts.value(landing)->ModelExtents(roomMin, roomMax);
		AuScSelection selection;
		selection.insert(liftId, AuScSelectInfo());
		selection.insert(landing, AuScSelectInfo());
		AuScParts added, changed, deleted;
		const bool cut = parts.JigCutParts(AuId(), selection, added, changed, deleted);
		quint16 doorId = 0;
		if(cut)
			for(AuScParts::const_iterator pi = added.cbegin(); pi != added.cend(); ++pi)
				if((*pi)->IsDoor())
					doorId = pi.key();
		if(!doorId || !changed.contains(landing) || !changed.contains(liftId))
		{
			error = QString("could not cut the door of stop \"%1\"; its box must pass through the car wall and the "
					"landing wall").arg(name);
			return false;
		}
		AuScPart* door = parts.value(doorId);
		door->SetState(AuScDoor::Closed);
		door->SetGroupName(stop.value("landing").toString().left(64));
		NoteDoorRef(stop, doorId);

		const double mid = throughX ? (at.x + to.x) / 2 : (at.y + to.y) / 2;
		const double reach = thickness / 2 + c_DoorReach;
		const double out = mid > (throughX ? (roomMin.x + roomMax.x) / 2 : (roomMin.y + roomMax.y) / 2) ? 1 : -1;
		AuScRoomVoid passage;
		passage.AddFaces(Passage(at, to, throughX, mid - out * reach, mid + out * reach, c_CharacterInset));
		if(!SetGravity(passage, obj, error))
			return false;
		passage.SetAssociatedPart(doorId, AuScDoor::Open);
		if(!AddPart(passage, obj, parts, error))
			return false;
		AuPoint from((at.x + to.x) / 2, (at.y + to.y) / 2, at.z + c_CharacterInset);
		AuPoint end(from);
		(throughX ? from.x : from.y) = mid - out * reach;		// Landing side.
		(throughX ? end.x : end.y) = mid + out * reach;		// Inside the car.
		AuScPathWalk path;
		path.MakePath(from, end);
		path.SetAssociatedPart(doorId, AuScDoor::Open);
		pathId = AddPart(path, obj, parts, error);
		if(!pathId)
			return false;
		return true;
	}

	// A car, the opening in its side, and the stops it travels between, each with a landing door of the same name.
	bool ReadTurboLift(const QJsonObject& obj, AuScParts& parts, AuAiRoomRefs& rooms, AuAiRoomRefs& hulls, QString& error)
	{
		QJsonObject car = obj.value("car").toObject();
		QJsonObject inside = obj.value("void").toObject();
		car.insert("type", QString("room"));
		car.insert("group", obj.value("group"));
		car.remove("ref");
		inside.insert("type", QString("roomVoid"));
		inside.insert("group", obj.value("group"));
		const QJsonObject opening = obj.value("door").toObject();
		const QJsonArray stops = obj.value("stops").toArray();
		AuPoint lo, hi;
		if(!ReadPoint(opening.value("min"), lo) || !ReadPoint(opening.value("max"), hi) || stops.size() < 2
				|| stops.size() > 16)
		{
			error = "needs \"car\", \"void\", \"door\": {\"min\", \"max\"} and 2 to 16 \"stops\"";
			return false;
		}
		const bool throughX = hi.x - lo.x < hi.y - lo.y;
		const double thickness = throughX ? hi.x - lo.x : hi.y - lo.y;
		if(thickness < c_MinEdge || thickness > c_MaxDoorThickness || (throughX ? hi.y - lo.y : hi.x - lo.x) < c_MinDoorWidth
				|| hi.z - lo.z < c_MinDoorHeight)
		{
			error = QString("needs a \"door\" box at least %1 ft wide and %2 ft high").arg(c_MinDoorWidth).arg(c_MinDoorHeight);
			return false;
		}

		// Build the lift exactly as Make Turbo Lift does, from a room, its void and a door jig.
		AuScParts temp;
		AuAiRoomRefs tempRooms, tempHulls;
		if(!ReadShape(car, temp, tempRooms, tempHulls, error))
			return false;
		const quint16 carId = parts.AddPart(*temp.cbegin().value());
		temp = AuScParts();
		if(!ReadShape(inside, temp, tempRooms, tempHulls, error))
			return false;
		const quint16 voidId = parts.AddPart(*temp.cbegin().value());
		AuScDoorJig jig;
		jig.AddFaces(Box(AuPoint(lo.x, lo.y, lo.z + c_DoorSill), hi));
		const quint16 jigId = AddPart(jig, obj, parts, error);
		AuScSelection make;
		make.insert(carId, AuScSelectInfo());
		make.insert(voidId, AuScSelectInfo());
		make.insert(jigId, AuScSelectInfo());
		AuScParts made, gone;
		quint16 liftId = 0;
		if(carId && voidId && jigId && parts.MakeTurboLift(make, made, gone))
			for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
				if((*pi)->IsTurboLiftMesh())
					liftId = qMax(liftId, pi.key());
		if(!liftId)
		{
			error = "could not be made into a turbo lift";
			return false;
		}
		AuScLift* lift = static_cast<AuScLift*>(parts.value(liftId));
		lift->SetGroupName(obj.value("group").toString().left(64));

		QList<quint16> links;
		QString firstStop;
		for(int i=0; i<stops.size(); i++)
		{
			const QJsonObject stop = stops[i].toObject();
			if(i == 0)
				firstStop = stop.value("name").toString();
			// AddStop takes a repeated name as a request to reset it.
			if(static_cast<AuScLift*>(parts.value(liftId))->StopNames().contains(stop.value("name").toString()))
			{
				error = "has two stops with the same name, or a name the designer rejects";
				return false;
			}
			quint16 pathId = 0;
			if(!AddLiftStop(obj, stop, parts, rooms, liftId, lo, hi, pathId, error))
				return false;
			links.append(pathId);
		}
		static_cast<AuScLift*>(parts.value(liftId))->SetStop(firstStop);
		g_LiftLinks.append(links);
		return true;
	}

	// One more stop for a lift the design already has, named in "refs".
	bool ReadLiftStop(const QJsonObject& obj, AuScParts& parts, const AuAiRoomRefs& rooms, QString& error)
	{
		const quint16 liftId = g_LiftRefs.value(obj.value("lift").toString());
		if(!liftId)
		{
			error = "needs \"lift\" to be a turbo lift named in \"refs\"";
			return false;
		}
		AuScLift* lift = static_cast<AuScLift*>(parts.value(liftId));
		const QString name = obj.value("name").toString();
		if(lift->StopNames().contains(name))
		{
			error = "names a stop the lift already has";
			return false;
		}
		const QString was = lift->AtStop();
		// The opening in the car, where the car was drawn, is kept in the lift's door jig.
		AuScPart* drawn = lift->Clone();
		static_cast<AuScLift*>(drawn)->SetStop(QString());
		static_cast<AuScLift*>(drawn)->SetState(AuScLift::DoorJig);
		AuScFaceList jig;
		drawn->Faces(jig);
		AuPoint lo, hi;
		if(!jig.isEmpty())
			jig.Extents(lo, hi);
		const bool usable = !jig.isEmpty();
		delete drawn;
		if(!usable)
		{
			error = "names a lift without a door jig, so where its door belongs is not known";
			return false;
		}
		lo.z -= c_DoorSill;
		quint16 pathId = 0;
		if(!AddLiftStop(obj, obj, parts, rooms, liftId, lo, hi, pathId, error))
			return false;
		if(!was.isEmpty())
			static_cast<AuScLift*>(parts.value(liftId))->SetStop(was);
		g_LiftSeeds.insert(pathId);		// The lift itself leads there.
		return true;
	}

	// The point at height "z" on the line from "a" to "b".
	AuPoint Between(const AuPoint& a, const AuPoint& b, double z)
	{
		const double t = (z - a.z) / (b.z - a.z);
		return AuPoint(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, z);
	}

	bool ReadLadder(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint bottom, top, facing;
		if(!ReadPoint(obj.value("bottom"), bottom) || !ReadPoint(obj.value("top"), top) || top.z - bottom.z < 1
				|| !ReadPoint(obj.value("facing"), facing) || std::fabs(facing.z) > c_MinEdge || Length(facing) < c_MinEdge)
		{
			error = "needs \"bottom\", \"top\" above it, and a level \"facing\" direction for a person on the ladder";
			return false;
		}
		const double len = Length(facing);
		const AuPoint foot(bottom.x, bottom.y, bottom.z + c_LadderFoot), head(top.x, top.y, top.z + c_LadderHead);
		// Crew often hang up on ladders, so one is only a way between decks if the file asks for that. Its foot still
		// joins the walk paths: a ladder joined to nothing strands any crew member for whom it is the nearest path.
		const bool crew = obj.value("crew").toBool(false);
		g_LadderEnds << qMakePair(bottom, foot);
		if(crew)
			g_LadderEnds << qMakePair(top, head);
		else
			g_PlayerTops << head;
		quint16 hatch = 0;
		if(obj.contains("hatch"))
		{
			hatch = g_DoorRefs.value(obj.value("hatch").toString());
			if(!hatch)
			{
				error = "needs \"hatch\" to be the \"ref\" of a hatch listed before it";
				return false;
			}
		}
		// Several pieces, as on shipped designs. A crew member bumped off on the way down only takes hold again where
		// another piece of ladder begins; one long piece leaves them standing in the air. Only the pieces from just
		// under the upper deck are linked to the hatch, so the ladder can be taken from below while it is closed.
		QVector<AuPoint> joints;
		joints << foot;
		const double under = top.z - c_LadderUnder, over = top.z + c_LadderOver;
		if(under > foot.z + 0.5)
			joints << Between(foot, head, under);
		if(over > joints.last().z + 0.5)
			joints << Between(foot, head, over);
		joints << head;
		for(int i=1; i<joints.size(); i++)
		{
			AuScPathLadder path;
			path.MakePath(joints[i-1], joints[i]);
			path.SetFacing(AuPoint(facing.x / len, facing.y / len, 0));
			if(hatch && joints[i].z > under + c_MinEdge)
				path.SetAssociatedPart(hatch, AuScDoor::Open);
			const quint16 id = AddPart(path, obj, parts, error);
			if(!id)
				return false;
			if(!crew)
				g_PlayerLadders.insert(id);
		}
		return true;
	}

	// Visible steps along a ramp that the room void's floor provides, and the walk path up them.
	bool ReadStairs(const QJsonObject& obj, AuScParts& parts, AuAiRoomRefs& rooms, AuAiRoomRefs& hulls, QString& error)
	{
		AuPoint from, to;
		const double width = obj.value("width").toDouble(4);
		const double riser = obj.value("stepHeight").toDouble(0.75);
		if(!ReadPoint(obj.value("from"), from) || !ReadPoint(obj.value("to"), to) || to.z - from.z < 0.5 || width < 2
				|| riser < 0.25 || riser > 2)
		{
			error = "needs \"from\" and a higher \"to\" on the sloping void floor, a \"width\" of at least 2 and "
					"a \"stepHeight\" from 0.25 to 2";
			return false;
		}
		const AuPoint run(to.x - from.x, to.y - from.y, 0);
		const double length = Length(run);
		const int count = int(std::ceil((to.z - from.z) / riser - 1e-6));
		if(length < 1 || count > 200)
		{
			error = "needs the stairs to travel at least 1 ft and have no more than 200 steps";
			return false;
		}
		const AuPoint side(-run.y / length * width / 2, run.x / length * width / 2, 0);
		const double rise = (to.z - from.z) / count;
		// One folded strip: a riser and a tread for each step, and a last half riser up to the top landing. The treads
		// straddle the ramp, so the void floor carries the walker and no hidden faces are spent on solid steps.
		QList<QPair<double, double> > profile;		// How far along the run, and height.
		for(int i=0; i<count; i++)
		{
			const double height = from.z + rise * (i + 0.5);
			profile << qMakePair(double(i) / count, height - rise) << qMakePair(double(i) / count, height);
		}
		profile << qMakePair(1.0, to.z - rise / 2) << qMakePair(1.0, to.z);
		QJsonArray vertices, faces;
		for(int i=0; i<profile.size(); i++)
		{
			const double t = profile[i].first;
			for(int w=-1; w<=1; w+=2)
				vertices.append(QJsonArray() << from.x + run.x * t + side.x * w << from.y + run.y * t + side.y * w
						<< profile[i].second);
			if(i)
			{
				QJsonObject face;
				face.insert("v", QJsonArray() << i*2 - 2 << i*2 << i*2 + 1 << i*2 - 1);
				face.insert("paint", obj.value("paint").toString("#7d838c"));
				faces.append(face);
			}
		}
		QJsonObject mesh;
		mesh.insert("type", QString("mesh"));
		mesh.insert("group", obj.value("group"));
		mesh.insert("vertices", vertices);
		mesh.insert("faces", faces);
		if(!ReadShape(mesh, parts, rooms, hulls, error))
			return false;
		AuScPathWalk path;
		path.MakePath(AuPoint(from.x, from.y, from.z + c_CharacterInset), AuPoint(to.x, to.y, to.z + c_CharacterInset));
		return AddPart(path, obj, parts, error);
	}

	// "existing", if given, holds the paths already in the design, which new paths must then lead from.
	bool JoinWalkPaths(AuScParts& parts, const AuScParts* existing, QString& error)
	{
		QList<quint16> manual, all;
		QVector<AuPoint> doorEnds;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			if(!(*pi)->IsPath() || g_Present.contains(pi.key()))
				continue;
			all.append(pi.key());
			const AuScPathSeg seg = (*pi)->PathSegment(0);
			AuScParts::const_iterator door = parts.constFind((*pi)->AssociatedPartId());
			if(g_PlayerLadders.contains(pi.key()))
				continue;			// Walk paths are only led to its foot, below.
			if((door != parts.cend() && (*door)->IsDoor()) || (*pi)->Type() != AuScPart::Part_PathWalk)
				doorEnds << seg.Loc1() << seg.Loc2();
			else
				manual.append(pi.key());
		}
		if(manual.isEmpty())
			return true;				// A file without walk paths of its own is for players only.
		QList<AuScPathSeg> old;
		if(existing)
			for(AuScParts::const_iterator pi = existing->cbegin(); pi != existing->cend(); ++pi)
				if((*pi)->IsPath())
				{
					const AuScPathSeg seg = (*pi)->PathSegment(0);
					old.append(seg);
					doorEnds << seg.Loc1() << seg.Loc2();
				}
		foreach(quint16 id, manual)
		{
			const AuScPathSeg seg = parts.value(id)->PathSegment(0);
			AuPoint ends[2] = { seg.Loc1(), seg.Loc2() };
			for(int e=0; e<2; e++)
			{
				double nearest = c_PathSnap;
				AuPoint to = ends[e];
				// A walk path drawn to a ladder, at any height up to its end, is led to that end.
				typedef QPair<AuPoint, AuPoint> AuAiLadderEnd;
				foreach(const AuAiLadderEnd& l, g_LadderEnds)
					if(std::hypot(ends[e].x - l.first.x, ends[e].y - l.first.y) < 1 && ends[e].z > l.first.z - c_MinEdge
							&& ends[e].z < l.second.z + 1)
					{
						ends[e] = to = l.second;
						nearest = 0;
					}
				foreach(const AuPoint& d, doorEnds)
				{
					const double dist = Length(Sub(d, ends[e]));
					if(dist < nearest)
					{
						nearest = dist;
						to = d;
					}
				}
				ends[e] = to;
			}
			foreach(const AuPoint& t, g_PlayerTops)
				if(Length(Sub(t, ends[0])) < c_MinEdge || Length(Sub(t, ends[1])) < c_MinEdge)
				{
					error = "A walk path reaches the top of a ladder that is not a crew route. End it short of the ladder, "
							"or give the ladder \"crew\": true.";
					return false;
				}
			if(Length(Sub(ends[0], ends[1])) >= c_MinEdge)
				static_cast<AuScPathWalk*>(parts.value(id))->MakePath(ends[0], ends[1]);
		}

		QSet<quint16> reached;
		QList<quint16> todo;
		if(old.isEmpty())
		{
			todo.append(manual.first());
			reached.insert(manual.first());
		}
		else
			foreach(quint16 id, all)
				foreach(const AuScPathSeg& there, old)
					if(!reached.contains(id) && parts.value(id)->PathSegment(0).IsAt(there))
					{
						todo.append(id);
						reached.insert(id);
					}
		foreach(quint16 id, all)
			if(g_LiftSeeds.contains(id) && !reached.contains(id))
			{
				todo.append(id);
				reached.insert(id);
			}
		while(!todo.isEmpty())
		{
			const quint16 current = todo.takeLast();
			const AuScPathSeg seg = parts.value(current)->PathSegment(0);
			QList<quint16> ridden;
			foreach(const QList<quint16>& link, g_LiftLinks)
				if(link.contains(current))
					ridden += link;
			foreach(quint16 id, all)
				if(!reached.contains(id) && (ridden.contains(id) || parts.value(id)->PathSegment(0).IsAt(seg)))
				{
					reached.insert(id);
					todo.append(id);
				}
		}
		foreach(quint16 id, all)
			if(!reached.contains(id))
			{
				const AuScPathSeg seg = parts.value(id)->PathSegment(0);
				error = QString("The walk paths are not one network, so crew cannot get everywhere: the path from "
						"(%1, %2, %3) to (%4, %5, %6) is not joined to the rest. Paths join only where ends meet exactly, and "
						"crew need stairs or a lift between decks unless a ladder has \"crew\": true.")
						.arg(seg.Loc1().x).arg(seg.Loc1().y).arg(seg.Loc1().z)
						.arg(seg.Loc2().x).arg(seg.Loc2().y).arg(seg.Loc2().z);
				return false;
			}
		return true;
	}

	bool IsParking(const AuScPart& part)
	{
		const AuScPart::PART_TYPE type = part.Type();
		return type == AuScPart::Part_GroundVehicleParkingSpot || type == AuScPart::Part_SpaceVehicleParkingSpot
				|| type == AuScPart::Part_WaterVehicleParkingSpot || type == AuScPart::Part_RocketParkingSpot
				|| type == AuScPart::Part_VehicleSpot || type == AuScPart::Part_SpaceVehicleLauncher;
	}

	// A parking spot, vehicle spot or item spot lies flat on the floor of a room, facing "look".
	bool PlaceSpot(AuScIcon& spot, const QJsonObject& obj, AuScParts& parts, bool vehicle, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		if(vehicle)
		{
			// Parked vehicles must not share floor.
			spot.MakeIcon(at, float(std::atan2(-look.x, look.y)), AuMatrix4x4());
			AuPoint lo, hi;
			FaceExtents(spot, lo, hi);
			for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
			{
				AuPoint min, max;
				if(IsParking(**pi) && FaceExtents(**pi, min, max) && lo.x < max.x - c_MinEdge && hi.x > min.x + c_MinEdge
						&& lo.y < max.y - c_MinEdge && hi.y > min.y + c_MinEdge && std::fabs(lo.z - min.z) < 1)
				{
					error = "overlaps another parking spot or launch pad";
					return false;
				}
			}
		}
		return AddMarker(spot, obj, at, look, parts, error);
	}

	bool ReadParkingSpot(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const QString kind = obj.value("vehicles").toString();
		AuScSpaceVehicleParkingSpot space;
		AuScRocketParkingSpot rocket;
		AuScGroundVehicleParkingSpot ground;
		AuScWaterVehicleParkingSpot water;
		if(kind == "space")
			return PlaceSpot(space, obj, parts, true, error);
		if(kind == "rocket")
			return PlaceSpot(rocket, obj, parts, true, error);
		if(kind == "ground")
			return PlaceSpot(ground, obj, parts, true, error);
		if(kind == "water")
			return PlaceSpot(water, obj, parts, true, error);
		error = "needs \"vehicles\": space, rocket, ground or water";
		return false;
	}

	// The same choices as the designer's spot dialog.
	COMMODITYID FindCommodity(const QString& name, bool vehicle)
	{
		for(DbCommodityArray::const_iterator ci = g_Au.m_CommodityArray.cbegin(); ci != g_Au.m_CommodityArray.cend(); ci++)
		{
			const COMMODITYID cid = (COMMODITYID)(*ci).m_id;
			if(cid <= CID_Invalid || QString((*ci).m_name).compare(name, Qt::CaseInsensitive))
				continue;
			if(vehicle ? DbCommodity::IsVehicle(cid) && DaVehicle::ParkingSpotType(cid) != SPOT_Invalid
					: !DbCommodity::IsVehicle(cid) && cid != CID_Money && !DbCommodity::IsPatent(cid))
				return cid;
		}
		return CID_Invalid;
	}

	bool ReadSpot(const QJsonObject& obj, AuScParts& parts, bool vehicle, QString& error)
	{
		const char* key = vehicle ? "vehicle" : "item";
		const COMMODITYID cid = FindCommodity(obj.value(key).toString(), vehicle);
		if(cid == CID_Invalid)
		{
			error = QString("needs \"%1\" to name %2 as the designer's spot list does").arg(key)
					.arg(vehicle ? "a vehicle" : "an item");
			return false;
		}
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		const double rot = std::atan2(-look.x, look.y);
		if(vehicle)
		{
			AuScVehicleSpot spot;
			spot.SetCommodity(cid);
			spot.SetRotation(rot);
			return PlaceSpot(spot, obj, parts, true, error);
		}
		const QString sw = obj.value("switch").toString("none");
		if(sw != "none" && sw != "on" && sw != "off")
		{
			error = "needs \"switch\" to be none, on or off";
			return false;
		}
		AuScItemSpot spot;
		spot.SetCommodity(cid);
		spot.SetRotation(rot);
		spot.SetSwitch(sw == "on" ? AuScItemSpot::Switch_On : sw == "off" ? AuScItemSpot::Switch_Off
				: AuScItemSpot::Switch_None);
		return PlaceSpot(spot, obj, parts, false, error);
	}

	// A launch pad and the point outside the ship that the launcher throws vehicles to.
	bool ReadLauncher(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint exit;
		if(!ReadPoint(obj.value("exit"), exit))
		{
			error = "needs \"exit\", the point outside the hull that vehicles are launched to";
			return false;
		}
		AuPoint at;
		if(ReadPoint(obj.value("at"), at) && Length(Sub(exit, at)) < 20)
		{
			error = "needs \"exit\" well away from \"at\"";
			return false;
		}
		AuScSpaceVehicleLauncher launcher;
		QSet<quint16> before;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
			before.insert(pi.key());
		if(!PlaceSpot(launcher, obj, parts, true, error))
			return false;
		// Set the exit once the pad is placed, as the designer's command does: placing the pad would move it.
		for(AuScParts::iterator pi = parts.begin(); pi != parts.end(); ++pi)
			if(!before.contains(pi.key()))
				static_cast<AuScSpaceVehicleLauncher*>(*pi)->SetExitLoc(exit);
		return true;
	}

	// A recovery runway. "at" is its terminating end inside the ship, and it runs toward "look". The game takes only that
	// end and the direction from the part, and always uses a 500 m runway, so the part itself is drawn small.
	bool ReadLandingSystem(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		AuScSpaceVehicleLandingSystem system;
		const double length = obj.value("length").toDouble(c_RunwayMarker);
		const double width = obj.value("width").toDouble(c_RunwayMarker / 2);
		if(length < 5 || width < 5 || length > system.IconFore() || width > system.IconLeft() + system.IconRight())
		{
			error = "needs \"length\" and \"width\" of at least 5 ft, no bigger than the designer's own runway";
			return false;
		}
		// As AuScIcon::MakeIcon, with the terminating end of the face kept on "at".
		AuMatrix4x4 plane;
		plane.Translate(at);
		plane.RotateZ(std::atan2(-look.x, look.y));
		system.MakeScreen(AuPoint(-width / 2, 0), AuPoint(width / 2, length), AuMatrix4x4());
		system.Transform(plane);
		system.SetFaceOpacity(.95f);
		return AddPart(system, obj, parts, error);
	}

	// Rotates 'p' about the line through 'pivot' along the unit vector 'axis'.
	AuPoint Swing(const AuPoint& p, const AuPoint& pivot, const AuPoint& axis, double angle)
	{
		const AuPoint v = Sub(p, pivot);
		const double c = std::cos(angle), s = std::sin(angle);
		const double along = (axis.x * v.x + axis.y * v.y + axis.z * v.z) * (1 - c);
		return AuPoint(pivot.x + v.x * c + (axis.y * v.z - axis.z * v.y) * s + axis.x * along,
				pivot.y + v.y * c + (axis.z * v.x - axis.x * v.z) * s + axis.y * along,
				pivot.z + v.z * c + (axis.x * v.y - axis.y * v.x) * s + axis.z * along);
	}

	// One landing gear leg made of boxes, which swings about a hinge as it retracts.
	bool ReadLandingGear(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const QJsonArray boxes = obj.value("boxes").toArray();
		AuPoint pivot, axis;
		const double fold = obj.value("fold").toDouble(90);
		const int steps = obj.value("steps").toInt(3);
		if(boxes.isEmpty() || boxes.size() > 16 || !ReadPoint(obj.value("pivot"), pivot)
				|| !ReadPoint(obj.value("axis"), axis) || Length(axis) < c_MinEdge)
		{
			error = "needs 1 to 16 \"boxes\", and a hinge given by \"pivot\" and \"axis\"";
			return false;
		}
		if(std::fabs(fold) > 180 || steps < 0 || steps > 9)
		{
			error = "needs \"fold\" within 180 degrees and \"steps\" from 0 to 9";
			return false;
		}
		const double len = Length(axis);
		axis = AuPoint(axis.x / len, axis.y / len, axis.z / len);
		const bool stowed = obj.value("showRetracted").toBool(false);

		// The faces of the leg swung through 'part' of the way to retracted.
		auto leg = [&](double part, AuScFaceList& out)
		{
			foreach(const QJsonValue& value, boxes)
			{
				const QJsonObject box = value.toObject();
				AuPoint lo, hi;
				const QColor paint(box.value("paint").toString("#5a6068"));
				if(!ReadPoint(box.value("min"), lo) || !ReadPoint(box.value("max"), hi) || hi.x - lo.x < c_MinEdge
						|| hi.y - lo.y < c_MinEdge || hi.z - lo.z < c_MinEdge || !paint.isValid())
				{
					error = "needs each of its \"boxes\" to have \"min\", \"max\" and optionally \"paint\"";
					return false;
				}
				QJsonArray vertices, faces;
				for(int v=0; v<8; v++)
				{
					const AuPoint q = Swing(AuPoint(v & 1 ? hi.x : lo.x, v & 2 ? hi.y : lo.y, v & 4 ? hi.z : lo.z), pivot,
							axis, part * fold * PI / 180);
					vertices.append(QJsonArray() << q.x << q.y << q.z);
				}
				const int corners[6][4] = {{1,3,2,0}, {6,7,5,4}, {4,5,1,0}, {3,7,6,2}, {2,6,4,0}, {5,7,3,1}};
				for(int f=0; f<6; f++)
				{
					QJsonObject face;
					face.insert("v", QJsonArray() << corners[f][0] << corners[f][1] << corners[f][2] << corners[f][3]);
					faces.append(face);
				}
				QJsonObject shape;
				shape.insert("vertices", vertices);
				shape.insert("faces", faces);
				AuScFaceList made;
				if(!ReadSolidFaces(shape, "hull", made, error))
					return false;
				AuScLandingGear painted;
				painted.AddFaces(made);
				AuScFaceList own;
				painted.Faces(own);
				for(AuScFaceList::iterator fi = own.begin(); fi != own.end(); ++fi)
					(*fi)->SetPaint(paint);
				out.AddFaces(own);
			}
			return true;
		};

		AuScLandingGear gear;
		AuScFaceList down;
		if(!leg(0, down))
			return false;
		gear.AddFaces(down);
		// In between shapes make the leg visibly swing. The designer's steps are tenths of the way to retracted.
		for(int i=1; i<=steps; i++)
		{
			const int tenth = qRound(10.0 * i / (steps + 1));
			AuScFaceList part;
			if(tenth < 1 || tenth > 9 || !gear.AddState(quint8(tenth)))
				continue;
			if(!leg(tenth / 10.0, part))
				return false;
			gear.AddFaces(part);
		}
		gear.AddState(AuScLandingGear::Retracted);
		if(stowed)
		{
			AuScFaceList up;
			if(!leg(1, up))
				return false;
			gear.AddFaces(up);
		}
		gear.SetState(AuScLandingGear::Extended);
		return AddPart(gear, obj, parts, error);
	}

	// A flat rectangle on a surface: "center" and "facing" as for a decal.
	bool ReadSurface(const QJsonObject& obj, const AuScParts& parts, double width, double height, AuPoint& center,
			AuPoint& across, QString& error)
	{
		AuPoint wall, facing;
		if(!ReadPoint(obj.value("center"), wall) || !ReadPoint(obj.value("facing"), facing)
				|| std::fabs(facing.z) > c_MinEdge || Length(facing) < c_MinEdge)
		{
			error = "needs \"center\", a point on a surface, and \"facing\", a level direction out of it";
			return false;
		}
		const double len = Length(facing);
		facing = AuPoint(facing.x / len, facing.y / len, 0);
		across = Cross(AuPoint(0, 0, 1), facing);
		center = AuPoint(wall.x + facing.x*c_PanelLift, wall.y + facing.y*c_PanelLift, wall.z);
		for(int i=0; i<5; i++)
		{
			const double a = i ? (i & 1 ? 0.49 : -0.49) * width : 0, b = i ? (i > 2 ? 0.49 : -0.49) * height : 0;
			if(!Backed(parts, AuPoint(center.x + across.x*a, center.y + across.y*a, center.z + b), facing, true))
			{
				error = "is not wholly on one flat surface listed earlier, clear of openings and edges";
				return false;
			}
		}
		return true;
	}

	// The plate that shows the name of whoever a berth is assigned to.
	bool ReadBerthName(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const quint16 berth = g_BerthRefs.value(obj.value("berth").toString());
		if(!berth)
		{
			error = "needs \"berth\", the \"ref\" of a berth listed before it";
			return false;
		}
		const double width = obj.value("width").toDouble(2), height = obj.value("height").toDouble(0.5);
		if(width < 0.5 || width > 8 || height < 0.25 || height > 3)
		{
			error = "needs \"width\" of 0.5 to 8 ft and \"height\" of 0.25 to 3 ft";
			return false;
		}
		AuPoint center, across;
		if(!ReadSurface(obj, parts, width, height, center, across, error))
			return false;
		AuScBerthName plate;
		plate.MakeScreen(AuPoint(center.x - across.x*width/2, center.y - across.y*width/2, center.z - height/2),
				AuPoint(center.x + across.x*width/2, center.y + across.y*width/2, center.z + height/2),
				AuMatrix4x4(center, across, AuPoint(0, 0, 1)));
		plate.FlattenVertices();
		plate.SetAssociatedPart(berth, 0);
		return AddPart(plate, obj, parts, error);
	}

	// A decal showing one copy of a palette texture, such as a user's own emblem.
	bool ReadCustomDecal(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		const double width = obj.value("width").toDouble(0), height = obj.value("height").toDouble(0);
		const int slot = obj.value("texture").toInt(-1);
		if(width < 0.5 || width > 60 || height < 0.25 || height > 30 || slot < 0 || slot > 14)
		{
			error = "needs \"width\" of 0.5 to 60 ft, \"height\" of 0.25 to 30 ft and a \"texture\" slot from 0 to 14";
			return false;
		}
		AuPoint center, across;
		if(!ReadSurface(obj, parts, width, height, center, across, error))
			return false;
		// A screen's face already shows one upright, unmirrored copy of a texture.
		AuScShipName screen;
		screen.MakeScreen(AuPoint(center.x - across.x*width/2, center.y - across.y*width/2, center.z - height/2),
				AuPoint(center.x + across.x*width/2, center.y + across.y*width/2, center.z + height/2),
				AuMatrix4x4(center, across, AuPoint(0, 0, 1)));
		screen.FlattenVertices();
		AuScFaceList made;
		screen.Faces(made);
		made.SetOpacity(.99f);		// Blended, so that clear parts of the picture can show the surface.
		for(AuScFaceList::iterator fi = made.begin(); fi != made.end(); ++fi)
			(*fi)->SetTextureIndex(quint8(slot));
		AuScDecal decal;
		decal.AddFaces(made);
		return AddPart(decal, obj, parts, error);
	}

	bool ReadCamera(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at;
		if(!ReadPoint(obj.value("at"), at))
		{
			error = "needs \"at\", the point the camera looks from";
			return false;
		}
		// The viewer looks around freely from the middle of the marker, so it has no facing.
		AuScCamera camera;
		camera.MakeIcon(at, 0, AuMatrix4x4());
		return AddPart(camera, obj, parts, error);
	}

	bool ReadGameTable(const QJsonObject& obj, AuScParts& parts, QString& error)
	{
		AuPoint at, look;
		if(!ReadPlacement(obj, at, look, error))
			return false;
		AuScGameTable table;
		return AddMarker(table, obj, at, look, parts, error);
	}

	bool ReadPart(const QJsonObject& obj, AuScParts& parts, AuAiRoomRefs& rooms, AuAiRoomRefs& hulls, QString& error)
	{
		const QString type = obj.value("type").toString();
		if(type == "walkPath")
			return ReadWalkPath(obj, parts, error);
		if(type == "decal")
			return ReadDecal(obj, parts, error);
		if(type == "lens")
			return ReadLens(obj, parts, error);
		if(type == "light")
			return ReadLight(obj, parts, error);
		if(type == "contrail")
			return ReadContrail(obj, parts, error);
		if(type == "turret")
			return ReadTurret(obj, parts, error);
		if(type == "berth")
			return ReadBerth(obj, parts, error);
		if(type == "troopPost")
			return ReadTroopPost(obj, parts, error);
		if(type == "podBay")
			return ReadPodBay(obj, parts, error);
		if(type == "panel" || type == "statusPanel")
			return ReadPanel(obj, parts, error);
		if(type == "berthName")
			return ReadBerthName(obj, parts, error);
		if(type == "customDecal")
			return ReadCustomDecal(obj, parts, error);
		if(type == "camera")
			return ReadCamera(obj, parts, error);
		if(type == "gameTable")
			return ReadGameTable(obj, parts, error);
		if(type == "station")
			return ReadStation(obj, parts, error);
		if(type == "deskStation")
			return ReadDeskStation(obj, parts, rooms, hulls, error);
		if(type == "console")
			return ReadConsole(obj, parts, error);
		if(type == "hull" || type == "roomVoid" || type == "mesh" || type == "room")
			return ReadShape(obj, parts, rooms, hulls, error);
		if(type == "door" || type == "hullDoor")
			return ReadDoor(obj, parts, rooms, hulls, type == "hullDoor", error);
		if(type == "window")
			return ReadWindow(obj, parts, rooms, hulls, error);
		if(type == "hatch")
			return ReadHatch(obj, parts, rooms, error);
		if(type == "turboLift")
			return ReadTurboLift(obj, parts, rooms, hulls, error);
		if(type == "liftStop")
			return ReadLiftStop(obj, parts, rooms, error);
		if(type == "ladder")
			return ReadLadder(obj, parts, error);
		if(type == "stairs")
			return ReadStairs(obj, parts, rooms, hulls, error);
		if(type == "barrier")
			return ReadBarrier(obj, parts, error);
		if(type == "parkingSpot")
			return ReadParkingSpot(obj, parts, error);
		if(type == "vehicleSpot" || type == "itemSpot")
			return ReadSpot(obj, parts, type == "vehicleSpot", error);
		if(type == "launcher")
			return ReadLauncher(obj, parts, error);
		if(type == "landingSystem")
			return ReadLandingSystem(obj, parts, error);
		if(type == "landingGear")
			return ReadLandingGear(obj, parts, error);
		if(type == "hullVoid")
			return ReadHullVoid(obj, parts, error);
		error = "has an unknown type; use hull, roomVoid, mesh, room, door, hullDoor, window, console, deskStation, station, panel, berth, troopPost, podBay, turret, decal, lens, light, contrail, walkPath, hatch, turboLift, liftStop, ladder, stairs, barrier, hullVoid, parkingSpot, vehicleSpot, itemSpot, launcher, landingSystem, landingGear, statusPanel, berthName, customDecal, camera or gameTable";
		return false;
	}
}

bool AuAiImport::FromJson(const QByteArray& json, AuScParts& parts, QString& error, QHash<QString, quint32>* systems,
		QHash<int, AuDesignTex>* palette, const AuScParts* existing, const QHash<QString, quint16>* refs,
		AuScParts* altered)
{
	if(json.size() > c_MaxFileBytes)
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
	QHash<QString, quint32> volumes;
	const QJsonObject systemObject = root.value("systems").toObject();
	for(QJsonObject::const_iterator si = systemObject.constBegin(); si != systemObject.constEnd(); ++si)
	{
		const double v = si.value().toDouble(-1);
		if(!SystemNames().contains(si.key()) || v < 0 || v > 1e9 || v != std::floor(v))
		{
			error = QString("\"systems\" takes whole cubic meters for %1.").arg(SystemNames().join(", "));
			return false;
		}
		volumes.insert(si.key(), quint32(v));
	}
	if(root.contains("structure"))
	{
		const QString name = root.value("structure").toString();
		if(name != "starship" && name != "spacecraft")
		{
			error = "\"structure\" is starship or spacecraft.";
			return false;
		}
		volumes.insert("structure", name == "starship" ? SC_Starship : SC_Spaceship);
	}
	if(!volumes.isEmpty() && !systems)
	{
		error = "System volumes cannot be applied here.";
		return false;
	}
	const bool changing = !root.value("changes").toArray().isEmpty() || root.contains("refs");
	if(changing && !existing)
	{
		error = "Changes to existing parts cannot be applied here.";
		return false;
	}
	if((array.isEmpty() && volumes.isEmpty() && !changing) || array.size() > c_MaxParts)
	{
		error = QString("The file needs 1 to %1 parts.").arg(c_MaxParts);
		return false;
	}
	QHash<int, AuDesignTex> textures;
	if(!ReadPalette(root.value("palette").toObject(), textures, error))
		return false;
	const int glassTexture = root.value("glassTexture").toInt(-1);
	if(glassTexture > 14)
	{
		error = "\"glassTexture\" is a texture slot from 0 to 14.";
		return false;
	}
	if(!textures.isEmpty() && !palette)
	{
		error = "A texture palette cannot be applied here.";
		return false;
	}
	g_Fitted.clear();
	g_LongWraps.clear();
	g_DoorTextures.clear();
	g_WeaponRefs.clear();
	g_BayVolumes.clear();
	g_DoorRefs.clear();
	g_LiftLinks.clear();
	g_LadderEnds.clear();
	g_PlayerLadders.clear();
	g_VoidRefs.clear();
	g_BerthRefs.clear();
	g_PlayerTops.clear();
	const QString hullWrap = root.value("hullWrap").toString();
	if(!hullWrap.isEmpty() && hullWrap != "long")
	{
		error = "\"hullWrap\" can only be \"long\".";
		return false;
	}
	g_WrapLong = hullWrap == "long";
	AuAiRoomRefs rooms, hulls;
	g_Present.clear();
	g_LiftRefs.clear();
	g_LiftSeeds.clear();
	if(changing)
	{
		parts = *existing;			// New parts are read among those the design has.
		for(AuScParts::const_iterator pi = existing->cbegin(); pi != existing->cend(); ++pi)
			g_Present.insert(pi.key());
		if(refs)
			for(QHash<QString, quint16>::const_iterator ri = refs->constBegin(); ri != refs->constEnd(); ++ri)
			{
				const AuScPart* part = parts.value(ri.value());
				const int type = part->Type();
				if(type == AuScPart::Part_Room || type == AuScPart::Part_Mesh)
					rooms.insert(ri.key(), ri.value());
				else if(type == AuScPart::Part_Hull)
					hulls.insert(ri.key(), ri.value());
				else if(type == AuScPart::Part_RoomVoid)
					g_VoidRefs.insert(ri.key(), ri.value());
				else if(type >= AuScPart::Part_BerthCapt && type <= AuScPart::Part_BerthTroop)
					g_BerthRefs.insert(ri.key(), ri.value());
				else if(type == AuScPart::Part_StationFireControl || type == AuScPart::Part_ConsoleFireControl)
					g_WeaponRefs.insert(ri.key(), ri.value());
				else if(part->IsTurboLiftMesh())
					g_LiftRefs.insert(ri.key(), ri.value());
				else if(part->IsDoor())
					g_DoorRefs.insert(ri.key(), ri.value());
				else
				{
					error = QString("\"refs\" cannot name a %1; use rooms, meshes, hulls, room voids, berths, weapon "
							"stations, doors or turbo lifts.").arg(part->TypeName());
					return false;
				}
			}
	}
	for(int i=0; i<array.size(); i++)
	{
		QString why;
		if(!ReadPart(array[i].toObject(), parts, rooms, hulls, why))
		{
			error = QString("Part %1 %2.").arg(i).arg(why);
			return false;
		}
	}
	if(!JoinWalkPaths(parts, changing ? existing : 0, error))
		return false;
	if(!g_BayVolumes.isEmpty() && !systems)
	{
		error = "Weapon bay volumes cannot be applied here.";
		return false;
	}
	for(QHash<QString, quint32>::const_iterator bi = g_BayVolumes.constBegin(); bi != g_BayVolumes.constEnd(); ++bi)
		volumes.insert(bi.key(), bi.value());
	Retexture(parts, glassTexture);
	TextureDoors(parts);
	// Only new parts are returned; existing ones that were cut go into "altered".
	foreach(quint16 id, g_Present)
	{
		AuScParts::iterator pi = parts.find(id);
		const AuScPart* before = existing->value(id);
		if(PartBytes(**pi) != PartBytes(*before))
		{
			if(!altered)
			{
				error = "Existing parts cannot be altered here.";
				return false;
			}
			if(!(*pi)->IsTurboLiftMesh())
				RetextureCuts(*before, **pi);
			altered->insert(id, (*pi)->Clone());
		}
		delete *pi;
		parts.erase(pi);
	}
	g_Present.clear();
	if(palette)
		*palette = textures;
	if(systems)
		*systems = volumes;
	return true;
}

bool AuAiImport::ApplySystems(const QHash<QString, quint32>& systems, AuScDesign& design, QString& error)
{
	design.RefreshObstructionsCache();		// Also works out the hull volume.
	auto volume = [&](const char* name, quint32 current)
	{
		return systems.value(name, current);
	};
	const quint32 maneuver = volume("maneuverDrive", design.ManeuverDriveVolume());
	const quint32 power = volume("powerPlant", design.PowerPlantVolume());
	const quint32 capacitor = volume("capacitor", design.CapacitorVolume());
	const quint32 fuel = volume("fuel", design.FuelVolume());
	const quint32 life = volume("lifeSupport", design.LifeSupportVolume());
	const quint32 hold = volume("hold", design.HoldVolume());
	const quint32 sensor = volume("sensor", design.SensorVolume());
	const quint32 shield = volume("shield", design.ShieldVolume());
	const quint32 cryo = volume("cryoBerth", design.CryoBerthVolume());
	// The FTL drive belongs to an engineer position, so it is stored against that part.
	AuScPartSet bays, drives;
	design.Parts().BaysAndFTLDrives(bays, drives);
	if(systems.contains("ftlDrive") && drives.size() != 1)
	{
		error = "\"ftlDrive\" needs a design with exactly one engineer position with an FTL drive.";
		return false;
	}
	const quint32 ftl = volume("ftlDrive", design.FTLDriveVolume());
	QHash<quint16, quint32> newBays;
	for(QSet<quint16>::const_iterator bi = bays.cbegin(); bi != bays.cend(); ++bi)
	{
		const QString key = BayKey(design.Parts().value(*bi)->OperatorLoc());
		if(systems.contains(key))
			newBays.insert(*bi, systems.value(key));
	}
	quint64 bayTotal = design.BayVolume();
	for(QHash<quint16, quint32>::const_iterator bi = newBays.constBegin(); bi != newBays.constEnd(); ++bi)
		bayTotal += quint64(bi.value()) - design.BayVolume(bi.key());
	const quint64 used = quint64(maneuver) + power + capacitor + fuel + life + hold + design.ArmorVolume()
			+ bayTotal + cryo + ftl + sensor + shield;
	if(used > design.HullVolume())
	{
		error = QString("The systems need %1 cubic meters but the hull holds %2.").arg(used).arg(design.HullVolume());
		return false;
	}
	if(systems.contains("structure"))
		design.SetStructure(SPACECRAFT_STRUCTURE(systems.value("structure")));
	if(systems.contains("ftlDrive"))
		design.SetFTLDriveVolume(*drives.cbegin(), ftl);
	for(QHash<quint16, quint32>::const_iterator bi = newBays.constBegin(); bi != newBays.constEnd(); ++bi)
		design.SetBayVolume(bi.key(), bi.value());
	design.SetManeuverDriveVolume(maneuver);
	design.SetPowerPlantVolume(power);
	design.SetCapacitorVolume(capacitor);
	design.SetFuelVolume(fuel);
	design.SetLifeSupportVolume(life);
	design.SetHoldVolume(hold);
	design.SetSensorVolume(sensor);
	design.SetShieldVolume(shield);
	design.SetCryoBerthVolume(cryo);
	design.SetSkeletonVolume(quint32(design.HullVolume() - used));
	return true;
}
