// AI assistance: reads a JSON file describing new parts.
#ifndef AUAIIMPORT_H
#define AUAIIMPORT_H

#include <QByteArray>
#include <QString>

class AuScParts;

namespace AuAiImport
{
	// Builds the parts described by 'json' into 'parts', which should be empty.
	// Returns false and describes the first problem in 'error' if anything is wrong; no part should be used then.
	bool FromJson(const QByteArray& json, AuScParts& parts, QString& error);
}

#endif
