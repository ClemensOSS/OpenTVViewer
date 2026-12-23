#pragma once

#include <QImage>

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

struct TeletextPageLink
{
	int page {};
	double x {};
	double y {};
	double width {};
	double height {};
};

class TeletextPageCache final
{
public:
	TeletextPageCache();
	~TeletextPageCache();
	TeletextPageCache(const TeletextPageCache&) = delete;
	TeletextPageCache& operator=(const TeletextPageCache&) = delete;

	void clear();
	void decode(std::span<const std::byte> payload);
	[[nodiscard]] std::vector<int> availablePages() const;
	[[nodiscard]] std::vector<int> takeUpdatedPages();
	[[nodiscard]] QImage pageImage(int page, int backgroundOpacity = 100);
	[[nodiscard]] std::vector<TeletextPageLink> pageLinks(int page);

private:
	class Impl;
	std::unique_ptr<Impl> _impl;
};
