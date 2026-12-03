// AI assistance: where to put someone aboard a ship that has no helm yet.
#include "auaistart.h"
//
#include "auscface.h"
#include "auscparts.h"

AuPoint AuAiStart::StartLocation(const AuScParts& parts)
{
	for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
		if(!(*pi)->IsOmitted() && (*pi)->IsHelm())
			return parts.HelmLocation();

	const double aboveFloor = 1.64;		// Feet, the height of a helm's operator location above its floor.
	AuPoint best(0, 0, 0);
	double bestSize = 0;
	for(AuScParts::const_iterator pi = parts.cbegin(); pi != parts.cend(); ++pi)
	{
		if((*pi)->IsOmitted() || (*pi)->Type() != AuScPart::Part_RoomVoid)
			continue;
		AuScFaceList faces;
		(*pi)->Faces(faces);
		AuPoint min, max;
		bool first = true;
		for(AuScFaceList::const_iterator fi = faces.cbegin(); fi != faces.cend(); ++fi)
			for(int i=0; i<(*fi)->VertexCount(); i++)
			{
				const AuScPoint v = (*fi)->Vertex(i);
				if(first)
					min = max = AuPoint(v.x, v.y, v.z);
				min = min.Min(v);
				max = max.Max(v);
				first = false;
			}
		const double size = double(max.x - min.x) * (max.y - min.y) * (max.z - min.z);
		if(!first && size > bestSize)
		{
			bestSize = size;
			best = AuPoint((min.x + max.x) / 2, (min.y + max.y) / 2, min.z + aboveFloor);
		}
	}
	return best;
}
