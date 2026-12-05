// AI assistance: changes to existing parts, listed under "changes" in an AI import file.
// The file format and what each operation leaves to be repaired are described in docs/ai/editing.md.
#include "auaiedit.h"
//
#include "auaiimport.h"
#include "auaiopening.h"
#include "audesign.h"
#include "auscdesign.h"
#include "auscface.h"
#include <QBuffer>
#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace
{
	const int c_MaxChanges = 512;
	const double c_MaxMove = 5250;		// Feet; the width of the design space.
	const double c_Stale = 0.01;		// Feet an expected extent may differ from the part's.

	bool ReadVec(const QJsonValue& value, AuPoint& out)
	{
		const QJsonArray a = value.toArray();
		if(a.size() != 3)
			return false;
		double v[3];
		for(int i=0; i<3; i++)
		{
			if(!a[i].isDouble() || std::fabs(a[i].toDouble()) > c_MaxMove)
				return false;
			v[i] = a[i].toDouble();
		}
		out = AuPoint(v[0], v[1], v[2]);
		return true;
	}

	bool Near(const AuPoint& a, const AuPoint& b)
	{
		return std::fabs(a.x - b.x) <= c_Stale && std::fabs(a.y - b.y) <= c_Stale && std::fabs(a.z - b.z) <= c_Stale;
	}

	QByteArray Bytes(const AuScPart& part)
	{
		QByteArray bytes;
		QDataStream out(&bytes, QIODevice::WriteOnly);
		part >> out;
		return bytes;
	}

	QString Label(quint16 id, const AuScPart& part)
	{
		return QString("%1 (part %2)").arg(part.TypeName()).arg(id);
	}

	// The file must still describe the part as it is in the design.
	bool CheckExpected(const QJsonObject& change, const AuScPart& part, QString& error)
	{
		const QJsonObject expect = change.value("expect").toObject();
		if(expect.value("type").toString() != part.TypeName())
		{
			error = QString("expects a \"%1\" but the part is a \"%2\". Export the design again")
					.arg(expect.value("type").toString(), part.TypeName());
			return false;
		}
		AuPoint min, max, wantMin, wantMax;
		if(!part.ModelExtents(min, max))
			return true;
		if(!ReadVec(expect.value("min"), wantMin) || !ReadVec(expect.value("max"), wantMax))
		{
			error = "needs the part's \"min\" and \"max\" in \"expect\", as exported";
			return false;
		}
		if(!Near(min, wantMin) || !Near(max, wantMax))
		{
			error = "does not match where the part is now. Export the design again";
			return false;
		}
		return true;
	}

	struct AuAiPaint
	{
		int m_Texture;			// -1 = leave alone, as for the others.
		bool m_SetPaint;
		QColor m_Paint;
		double m_Glow;
		int m_Effect;
	};

	bool ReadPaint(const QJsonObject& change, AuAiPaint& p, QString& error)
	{
		p.m_Texture = -1;
		p.m_SetPaint = false;
		p.m_Glow = -1;
		p.m_Effect = -1;
		if(change.contains("texture"))
		{
			const double t = change.value("texture").toDouble(-1);
			if(t < 0 || t > 14 || t != std::floor(t))
			{
				error = "has a \"texture\" slot outside 0 to 14";
				return false;
			}
			p.m_Texture = int(t);
		}
		if(change.contains("paint"))
		{
			const QString text = change.value("paint").toString();
			p.m_SetPaint = true;
			if(text == "none")
				p.m_Paint = QColor(0, 0, 0, 0);
			else
			{
				p.m_Paint = QColor(text);
				if(!p.m_Paint.isValid())
				{
					error = "has a bad \"paint\" color; use \"#rrggbb\", \"#aarrggbb\" or \"none\"";
					return false;
				}
				// As when painting in the designer, colors may not be nearly black.
				qreal h, s, v;
				p.m_Paint.getHsvF(&h, &s, &v);
				if(v < .05)
				{
					const int alpha = p.m_Paint.alpha();
					p.m_Paint.setHsvF(h, s, .05);
					p.m_Paint.setAlpha(alpha);
				}
			}
		}
		if(change.contains("selfIllumination"))
		{
			p.m_Glow = change.value("selfIllumination").toDouble(-1);
			if(p.m_Glow < 0 || p.m_Glow > 1)
			{
				error = "has a bad \"selfIllumination\"; use a number from 0 to 1";
				return false;
			}
		}
		if(change.contains("effect"))
		{
			const QString name = change.value("effect").toString();
			const int index = AuAiImport::EffectNames().indexOf(name);
			if(name != "none" && index < 0)
			{
				error = "has an unknown \"effect\"; use \"none\" or one of " + AuAiImport::EffectNames().join(", ");
				return false;
			}
			p.m_Effect = index < 0 ? int(EFF_None) : int(EFF_FTLDrive1) + index;
		}
		if(p.m_Texture < 0 && !p.m_SetPaint && p.m_Glow < 0 && p.m_Effect < 0)
		{
			error = "needs at least one of \"texture\", \"paint\", \"selfIllumination\" and \"effect\"";
			return false;
		}
		return true;
	}

	// Applies 'p' to the faces of the part's current state. An empty 'which' means every face.
	void PaintState(AuScPart& part, const AuAiPaint& p, const QList<int>& which)
	{
		AuScFaceList faces;
		part.Faces(faces);
		AuScSelection selection;
		AuScSelectInfo& info = selection[1];		// AuScSelectInfo cannot be assigned, so fill it where it is.
		if(which.isEmpty())
			for(int i=0; i<faces.size(); i++)
				info.m_Faces.insert(quint32(i));
		else
			foreach(int i, which)
				if(i < faces.size())
					info.m_Faces.insert(quint32(i));
		if(info.m_Faces.isEmpty())
			return;
		if(p.m_Texture >= 0)
			part.TextureFaces(info, SC_TEXTURE_INDEX(p.m_Texture));
		if(p.m_SetPaint)
			part.PaintFaces(info, p.m_Paint);
		if(p.m_Glow >= 0)
			part.SetFaceSelfIllumination(info, float(p.m_Glow));
		if(p.m_Effect >= 0)
			part.EffectFaces(info, SURFACE_EFFECT(p.m_Effect));
	}

	bool Repaint(const QJsonObject& change, AuScPart& part, QString& error)
	{
		if(part.Type() == AuScPart::Part_RoomVoid || part.Type() == AuScPart::Part_HullVoid
				|| part.Type() == AuScPart::Part_EnvironmentVoid || part.IsPath())
		{
			error = "cannot repaint a void or a path, which players never see";
			return false;
		}
		AuScFaceList faces;
		part.Faces(faces);
		if(faces.isEmpty())
		{
			error = "names a part with no surfaces to repaint";
			return false;
		}
		QList<int> which;
		if(change.contains("faces"))
		{
			foreach(const QJsonValue& v, change.value("faces").toArray())
			{
				const int i = v.toInt(-1);
				if(i < 0 || i >= faces.size())
				{
					error = QString("has a face number outside 0 to %1").arg(faces.size() - 1);
					return false;
				}
				which.append(i);
			}
			if(which.isEmpty())
			{
				error = "has an empty \"faces\" list; leave it out to repaint every face";
				return false;
			}
		}
		AuAiPaint p;
		if(!ReadPaint(change, p, error))
			return false;
		const QByteArray before = Bytes(part);
		AuScStatePart* stated = dynamic_cast<AuScStatePart*>(&part);
		if(stated)
		{
			// Doors and the like look the same in every state.
			const quint8 current = stated->State();
			foreach(quint8 state, stated->StateNames().keys())
				if(stated->HasState(state))
				{
					stated->AuScStatePart::SetState(state);
					PaintState(part, p, which);
				}
			stated->AuScStatePart::SetState(current);
		}
		else
			PaintState(part, p, which);
		if(Bytes(part) == before)
		{
			error = "changes nothing: the part already looks like that, or cannot be repainted that way";
			return false;
		}
		return true;
	}

	bool Move(const QJsonObject& change, AuScPart& part, QString& description, QString& error)
	{
		AuPoint by(0, 0, 0), about(0, 0, 0);
		double degrees = 0;
		if(change.contains("by") && !ReadVec(change.value("by"), by))
		{
			error = "needs \"by\" to be three distances in feet";
			return false;
		}
		if(change.contains("rotate"))
		{
			const QJsonObject r = change.value("rotate").toObject();
			degrees = r.value("degrees").toDouble(0);
			if(!ReadVec(r.value("about"), about) || degrees == 0 || std::fabs(degrees) > 360)
			{
				error = "needs \"rotate\" to have \"about\" [x,y,z] and \"degrees\" up to 360 either way";
				return false;
			}
		}
		if(by.x == 0 && by.y == 0 && by.z == 0 && degrees == 0)
		{
			error = "needs \"by\" or \"rotate\"";
			return false;
		}
		// Turned about a vertical axis first, then shifted.
		AuMatrix4x4 t;
		t.Translate(about.x + by.x, about.y + by.y, about.z + by.z);
		if(degrees != 0)
			t.RotateZ(degrees * 3.14159265358979323846 / 180);
		t.Translate(-about.x, -about.y, -about.z);
		const QByteArray before = Bytes(part);
		part.Transform(t);
		if(Bytes(part) == before)
		{
			error = "changes nothing: this part cannot be moved";
			return false;
		}
		AuPoint min, max;
		if(part.ModelExtents(min, max) && (std::max(std::fabs(min.x), std::fabs(max.x)) > c_MaxMove/2
				|| std::max(std::fabs(min.y), std::fabs(max.y)) > c_MaxMove/2
				|| std::max(std::fabs(min.z), std::fabs(max.z)) > c_MaxMove/2))
		{
			error = "would move the part outside the design space";
			return false;
		}
		QStringList what;
		if(degrees != 0)
			what << QString("turned %1 degrees").arg(degrees);
		if(by.x != 0 || by.y != 0 || by.z != 0)
			what << QString("shifted [%1, %2, %3] ft").arg(by.x).arg(by.y).arg(by.z);
		description = what.join(", ");
		return true;
	}

	// Gives an existing room, mesh or hull a new shape, keeping its id and what is linked to it.
	bool Replace(const QJsonObject& change, quint16 id, const AuScParts& parts, const QSet<quint16>& deleted,
			const QSet<quint16>& altered, AuAiEdit::AuAiChangeSet& edit, QString& error)
	{
		const AuScPart& part = *parts.value(id);
		const int type = part.Type();
		const QString kind = type == AuScPart::Part_Room ? "room" : type == AuScPart::Part_Mesh ? "mesh"
				: type == AuScPart::Part_Hull ? "hull" : "";
		if(kind.isEmpty())
		{
			error = "can only replace the shape of a room, mesh or hull";
			return false;
		}
		if(altered.contains(id) || deleted.contains(id))
			error = "replaces a part that the file also changes or deletes";
		if(!error.isEmpty())
			return false;
		QJsonObject shape = change.value("shape").toObject();
		shape.insert("type", kind);
		shape.remove("ref");
		QJsonObject doc;
		doc.insert("format", QString("openshores-ai-import"));
		doc.insert("version", 1);
		doc.insert("parts", QJsonArray() << shape);
		AuScParts made;
		QString why;
		if(!AuAiImport::FromJson(QJsonDocument(doc).toJson(), made, why) || made.count() != 1)
		{
			error = "has a bad \"shape\": " + why;
			return false;
		}
		AuScFaceList faces;
		(*made.cbegin())->Faces(faces);
		AuScPart* copy = part.Clone();
		copy->SetFaces(faces);
		// Doors and windows set in the old walls would not follow, and fittings must still have a surface under them.
		QList<quint16> ids = parts.keys();
		std::sort(ids.begin(), ids.end());
		foreach(quint16 other, ids)
		{
			const AuScPart* fitting = parts.value(other);
			if(!error.isEmpty() || other == id || deleted.contains(other))
				continue;
			const bool opening = fitting->IsDoor() || fitting->Type() == AuScPart::Part_Window;
			if(!opening && !fitting->IsConsole() && fitting->Type() != AuScPart::Part_Decal
					&& !dynamic_cast<const AuScScreen*>(fitting))
				continue;
			if(opening ? !AuAiOpening::LiesOn(*fitting, part) : AuAiOpening::KeepsSupport(*fitting, part, *copy))
				continue;
			error = opening ? QString("replaces a part that %1 is set in; remove it with removeOpening in the same file")
					.arg(Label(other, *fitting))
					: QString("would leave %1 without the surface it is on; keep that surface, or delete the fitting")
					.arg(Label(other, *fitting));
		}
		if(!error.isEmpty())
		{
			delete copy;
			return false;
		}
		delete edit.m_Changed.take(id);		// A filled opening in the old shape no longer matters.
		edit.m_Changed.insert(id, copy);
		return true;
	}

	// True if the door stands where the lift's car opening comes at this stop. Several lifts may use the same stop names.
	bool AtStop(const AuScPart& door, const AuScPart& lift, const QString& stop)
	{
		AuScPart* drawn = lift.Clone();
		static_cast<AuScLift*>(drawn)->SetStop(QString());
		static_cast<AuScLift*>(drawn)->SetState(AuScLift::DoorJig);
		AuScFaceList jig, faces;
		drawn->Faces(jig);
		delete drawn;
		door.Faces(faces);
		if(jig.isEmpty() || faces.isEmpty())
			return false;
		AuPoint lo, hi, min, max;
		jig.Extents(lo, hi);
		faces.Extents(min, max);
		const AuPoint by = static_cast<const AuScLift&>(lift).StopMatrixAt(stop).Translation();
		return min.x < hi.x + by.x && max.x > lo.x + by.x && min.y < hi.y + by.y && max.y > lo.y + by.y
				&& min.z < hi.z + by.z && max.z > lo.z + by.z;
	}

	// What moving or deleting parts may leave for someone to put right.
	void Warn(const AuScDesign& design, const QSet<quint16>& moved, const QSet<quint16>& deleted, QStringList& warnings)
	{
		QStringList openings, walls, routes, links;
		const AuScParts& parts = design.Parts();
		QList<quint16> ids = (moved + deleted).values();
		std::sort(ids.begin(), ids.end());
		foreach(quint16 id, ids)
		{
			const AuScPart* part = parts.value(id);
			const int type = part->Type();
			if(type == AuScPart::Part_Door || type == AuScPart::Part_Window)
				openings << Label(id, *part);
			else if(type == AuScPart::Part_Room || type == AuScPart::Part_Hull)
				walls << Label(id, *part);
			if(type == AuScPart::Part_Room || type == AuScPart::Part_RoomVoid || part->IsPath() || part->IsDoor()
					|| type == AuScPart::Part_Lift)
				routes << Label(id, *part);
		}
		// A part tied to a moved one stays behind unless it is moved too.
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			const quint16 other = (*pi)->AssociatedPartId();
			if(!other || !parts.contains(other) || deleted.contains(pi.key()) || deleted.contains(other))
				continue;
			if(moved.contains(pi.key()) != moved.contains(other))
				links << Label(pi.key(), **pi) + " is linked to " + Label(other, *parts.value(other));
		}
		if(!openings.isEmpty())
			warnings << "Openings cut in walls stay where they were, and none are cut at a new place. Check the walls around: "
					+ openings.join(", ") + ".";
		if(!walls.isEmpty())
			warnings << "Doors, windows and fittings set in these do not follow them: " + walls.join(", ") + ".";
		if(!links.isEmpty())
			warnings << "Only one of each linked pair moves: " + links.join("; ") + ".";
		if(!routes.isEmpty())
			warnings << "Check that crew can still walk their routes after changes to: " + routes.join(", ") + ".";
	}
}

bool AuAiEdit::UsesExisting(const QByteArray& json)
{
	const QJsonObject root = QJsonDocument::fromJson(json).object();
	return !root.value("changes").toArray().isEmpty() || root.contains("refs");
}

bool AuAiEdit::Read(const QByteArray& json, const AuScDesign& design, const AuId& viewerId, AuAiChangeSet& edit, QString& error)
{
	const QJsonObject root = QJsonDocument::fromJson(json).object();
	if(root.value("format").toString() != "openshores-ai-import" || root.value("version").toInt() != 1)
	{
		error = "This is not a version 1 AI import file.";
		return false;
	}
	const QJsonArray changes = root.value("changes").toArray();
	if(changes.size() > c_MaxChanges)
	{
		error = QString("The file may hold up to %1 changes.").arg(c_MaxChanges);
		return false;
	}
	const AuScParts& parts = design.Parts();
	QSet<quint16> moved, deleted, repainted, filled;
	QList<int> replacements;
	QList<quint16> openings;
	QSet<quint16> landings;				// Doors of removed lift stops.
	QSet<quint16> lifts;
	for(int i=0; i<changes.size(); i++)
	{
		const QJsonObject change = changes[i].toObject();
		const QString op = change.value("op").toString();
		const double number = change.value("id").toDouble(0);
		const quint16 id = number >= 1 && number <= 0xffff && number == std::floor(number) ? quint16(number) : 0;
		const AuScPart* part = id ? parts.value(id) : 0;
		QString why;
		if(op != "repaint" && op != "move" && op != "delete" && op != "removeOpening" && op != "replace"
				&& op != "removeStop")
			why = "needs \"op\" to be repaint, move, delete, removeOpening, replace or removeStop";
		else if(!part)
			why = "names a part \"id\" that is not in the design";
		else if(part->IsSealed() && !part->ArchId().IsNull() && part->ArchId() != viewerId)
			why = "names a part sealed by another architect";
		else if(part->IsLocked() || part->IsHidden())
			why = "names a locked or hidden part; unlock and show it first";
		else if(deleted.contains(id) || (op == "delete" && (moved.contains(id) || repainted.contains(id))))
			why = "changes a part that the file also deletes";
		else if(CheckExpected(change, *part, why))		// Always against the part as exported.
		{
			if(op == "removeStop")
			{
				const QString stop = change.value("stop").toString();
				if(!part->IsTurboLiftMesh())
					why = "can only remove a stop from a turbo lift";
				else if(moved.contains(id))
					why = "moves a lift it also removes a stop from";
				else
				{
					const bool had = edit.m_Changed.contains(id);
					AuScPart* copy = had ? edit.m_Changed.value(id) : part->Clone();
					if(!copy->DeleteStop(stop))
						why = QString("names a \"stop\" the lift does not have; it has %1").arg(part->StopNames().join(", "));
					if(had)
						;
					else if(why.isEmpty())
						edit.m_Changed.insert(id, copy);
					else
						delete copy;
				}
				if(why.isEmpty())
				{
					lifts.insert(id);
					edit.m_Summary << QString("Remove stop \"%1\" from %2").arg(stop, Label(id, *part));
					int doors = 0;
					for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
						if((*pi)->IsTurboLiftDoor() && (*pi)->StopName() == stop && AtStop(**pi, *part, stop))
						{
							if((*pi)->IsLocked() || (*pi)->IsHidden())
								why = "removes a stop whose door is locked or hidden";
							else if((*pi)->IsSealed() && !(*pi)->ArchId().IsNull() && (*pi)->ArchId() != viewerId)
								why = "removes a stop whose door is sealed by another architect";
							openings.append(pi.key());
							landings.insert(pi.key());
							doors++;
						}
					if(!doors)
						edit.m_Warnings << QString("No landing door was found for stop \"%1\"; check the walls there.").arg(stop);
				}
			}
			else if(op == "replace")
				replacements.append(i);		// Made after the other changes, when what is on the part is known.
			else if(op == "removeOpening")
			{
				if(!part->IsDoor() && part->Type() != AuScPart::Part_Window)
					why = "can only remove the opening of a door, hull door or window";
				else if(part->IsDoor() && part->IsTurboLiftDoor())
					why = "names a turbolift door; use removeStop on its lift";
				else if(moved.contains(id) || repainted.contains(id))
					why = "changes a part that the file also deletes";
				else
					openings.append(id);
			}
			else if(op == "delete")
			{
				deleted.insert(id);
				edit.m_Deleted.append(id);
				edit.m_Summary << "Delete " + Label(id, *part);
			}
			else
			{
				const bool had = edit.m_Changed.contains(id);
				AuScPart* copy = had ? edit.m_Changed.value(id) : part->Clone();
				QString description;
				const bool ok = op == "move" ? Move(change, *copy, description, why) : Repaint(change, *copy, why);
				if(!had)
				{
					if(ok)
						edit.m_Changed.insert(id, copy);
					else
						delete copy;
				}
				if(ok && op == "move")
				{
					moved.insert(id);
					edit.m_Summary << "Move " + Label(id, *part) + ": " + description;
				}
				else if(ok)
				{
					repainted.insert(id);
					edit.m_Summary << "Repaint " + Label(id, *part);
				}
			}
		}
		if(!why.isEmpty())
		{
			error = QString("Change %1 %2.").arg(i).arg(why);
			return false;
		}
	}
	// The openings to remove go, with everything linked to them, and the walls around are closed up.
	QSet<quint16> going = deleted;
	foreach(quint16 id, openings)
		going.insert(id);
	for(bool grew = true; grew && !openings.isEmpty();)
	{
		grew = false;
		for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		{
			const quint16 other = (*pi)->AssociatedPartId();
			if(!other || going.contains(pi.key()) || !openings.contains(other))
				continue;
			if((*pi)->IsLocked() || (*pi)->IsHidden() || edit.m_Changed.contains(pi.key()))
			{
				error = QString("%1 goes with a removed opening, but is locked, hidden or also changed.")
						.arg(Label(pi.key(), **pi));
				return false;
			}
			going.insert(pi.key());
			openings.append(pi.key());
			grew = true;
		}
	}
	foreach(quint16 id, openings)
	{
		const AuScPart* part = parts.value(id);
		if(!deleted.contains(id))
		{
			deleted.insert(id);
			edit.m_Deleted.append(id);
		}
		if(!part->IsDoor() && part->Type() != AuScPart::Part_Window)
		{
			edit.m_Summary << "Delete " + Label(id, *part);
			continue;
		}
		QList<quint16> walls;
		QString why;
		if(!AuAiOpening::Fill(id, parts, going, edit.m_Changed, walls, why, landings.contains(id) ? 1 : 2))
		{
			error = QString("%1 %2.").arg(Label(id, *part), why);
			return false;
		}
		QStringList names;
		foreach(quint16 wall, walls)
		{
			const AuScPart* w = parts.value(wall);
			if(w->IsSealed() && !w->ArchId().IsNull() && w->ArchId() != viewerId)
			{
				error = QString("%1 is sealed by another architect.").arg(Label(wall, *w));
				return false;
			}
			filled.insert(wall);
			names << Label(wall, *w);
		}
		edit.m_Summary << (names.isEmpty() ? "Remove " + Label(id, *part)
				: QString("Remove %1 and fill the opening in %2").arg(Label(id, *part), names.join(", ")));
	}
	foreach(int i, replacements)
	{
		const QJsonObject change = changes[i].toObject();
		const quint16 id = quint16(change.value("id").toDouble(0));
		QString why;
		if(!Replace(change, id, parts, deleted, moved + repainted, edit, why))
		{
			error = QString("Change %1 %2.").arg(i).arg(why);
			return false;
		}
		filled.remove(id);
		edit.m_Summary << "Replace the shape of " + Label(id, *parts.value(id));
		edit.m_Warnings << "Check lights, furniture, voids and walk paths around the reshaped " + Label(id, *parts.value(id)) + ".";
	}
	// A part left linked to a deleted one would point at nothing, or later at an unrelated new part.
	for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
	{
		const quint16 other = (*pi)->AssociatedPartId();
		if(other && deleted.contains(other) && !deleted.contains(pi.key()))
		{
			error = QString("%1 is linked to %2. Delete it as well.").arg(Label(pi.key(), **pi),
					Label(other, *parts.value(other)));
			return false;
		}
	}
	// A lift needs two stops to be any use, counting those the file adds.
	foreach(quint16 id, lifts)
	{
		int stops = edit.m_Changed.value(id)->StopNames().size();
		foreach(const QJsonValue& v, root.value("parts").toArray())
		{
			const QJsonObject added = v.toObject();
			if(added.value("type").toString() == "liftStop" && quint16(root.value("refs").toObject()
					.value(added.value("lift").toString()).toObject().value("id").toInt()) == id)
				stops++;
		}
		if(stops < 2)
		{
			error = QString("%1 would be left with fewer than two stops. Add another, or delete the whole lift.")
					.arg(Label(id, *parts.value(id)));
			return false;
		}
		edit.m_Warnings << "Check walk paths on the decks " + Label(id, *parts.value(id)) + " serves.";
	}
	// "refs": {"name": {"id": n, "expect": {...}}}
	const QJsonObject refs = root.value("refs").toObject();
	for(QJsonObject::const_iterator ri = refs.constBegin(); ri != refs.constEnd(); ++ri)
	{
		const QJsonObject ref = ri.value().toObject();
		const double number = ref.value("id").toDouble(0);
		const quint16 id = number >= 1 && number <= 0xffff && number == std::floor(number) ? quint16(number) : 0;
		const AuScPart* part = id ? parts.value(id) : 0;
		QString why;
		if(!part)
			why = "names a part \"id\" that is not in the design";
		else if(part->IsSealed() && !part->ArchId().IsNull() && part->ArchId() != viewerId)
			why = "names a part sealed by another architect";
		else if(part->IsLocked() || part->IsHidden())
			why = "names a locked or hidden part; unlock and show it first";
		else if(deleted.contains(id))
			why = "names a part that the file deletes";
		else
			CheckExpected(ref, *part, why);
		if(!why.isEmpty())
		{
			error = QString("Ref \"%1\" %2.").arg(ri.key(), why);
			return false;
		}
		edit.m_Refs.insert(ri.key(), id);
	}
	// Openings that were filled in need no warning; the paths that led to them do.
	QSet<quint16> gone = deleted;
	foreach(quint16 id, openings)
		gone.remove(id);
	Warn(design, moved, gone, edit.m_Warnings);
	if(!openings.isEmpty())
		edit.m_Warnings << "Walk paths that led through a removed door are left where they are; check them. Seams may show "
				"where holes were filled.";
	return true;
}

void AuAiEdit::Apply(const AuAiChangeSet& edit, AuScDesign& design)
{
	AuScParts swap(edit.m_Changed);
	design.UndoRedoSwap(swap);
	AuScParts gone;
	foreach(quint16 id, edit.m_Deleted)
		design.PartDelete(id, gone);
}

void AuAiEdit::AddCuts(const AuScParts& altered, const AuScDesign& design, AuAiChangeSet& edit)
{
	QList<quint16> ids = altered.keys();
	std::sort(ids.begin(), ids.end());
	foreach(quint16 id, ids)
	{
		const AuScPart& part = *design.Parts().value(id);
		edit.m_Summary << (part.IsTurboLiftMesh() ? "Add a stop to " : "Cut an opening in ") + Label(id, part);
		const bool had = edit.m_Changed.contains(id);
		if(had)
			delete edit.m_Changed.take(id);		// The cut version already includes any other change.
		edit.m_Changed.insert(id, altered.value(id)->Clone());
	}
}
