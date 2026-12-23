#pragma once

#include <QString>

struct ChannelStream
{
	int pid {};
	int streamType {};
	QString kind;
	QString description;
	QString language;
	int subtitleType {};
	int compositionPageId {};
	int ancillaryPageId {};
	int teletextType {};
	int teletextMagazine {};
	int teletextPage {};

	bool operator==(const ChannelStream&) const = default;
};
