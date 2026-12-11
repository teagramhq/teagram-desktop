/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QUrl>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace MTP {
struct CustomServer;
} // namespace MTP

namespace Core::FragmentLinkV1 {

enum class Type : uchar {
	Profile = 1,
	PublicMessage = 2,
	PrivateChannelMessage = 3,
	JoinChat = 4,
	SignUpInvite = 5,
	StickerSet = 6,
	EmojiSet = 7,
};

struct Link {
	Type type = Type::Profile;
	QString host;
	QString username;
	quint64 channelId = 0;
	quint64 messageId = 0;
	QByteArray hash;
	QByteArray secret;
	QString shortName;

	friend bool operator==(const Link &, const Link &) = default;
};

enum class UrlStatus {
	NotV1,
	Invalid,
	Valid,
};

struct UrlResult {
	UrlStatus status = UrlStatus::NotV1;
	Link link;
};

class ConfirmationGate final {
  public:
	template <typename Show, typename Confirmed>
	void request(const Link &link, Show &&show, Confirmed &&confirmed) {
		cancel();
		const auto generation = ++_generation;
		const auto awaiting = std::make_shared<bool>(true);
		auto close = show(link, [this, generation, link, awaiting,
								 confirmed = std::forward<Confirmed>(
									 confirmed)](bool accepted) mutable {
			*awaiting = false;
			if (generation != _generation) {
				return;
			}
			_closePending = {};
			if (accepted) {
				confirmed(link);
			}
		});
		if (generation == _generation && *awaiting) {
			_closePending = std::move(close);
		} else if (close) {
			close();
		}
	}

	void cancel() {
		++_generation;
		auto close = std::exchange(_closePending, {});
		if (close) {
			close();
		}
	}

  private:
	std::uint64_t _generation = 0;
	std::function<void()> _closePending;
};

using ConsentResult = std::function<void(bool)>;
using ConfirmationCloser = std::function<void()>;

struct UrlDispatchHandlers {
	// sameOrigin: the link names the server the originating account
	// already uses, so accepting it opens in that account.
	std::function<ConfirmationCloser(const Link &, bool sameOrigin,
									 ConsentResult)>
		showOtherServerConfirmation;
	std::function<void(const Link &)> openOtherServer;
	std::function<void(const Link &)> openDefaultServer;
};

[[nodiscard]] std::optional<Link> Decode(const QString &fragment);
[[nodiscard]] UrlResult DecodeUrl(const QString &url);
// Every incoming URL dispatch invalidates an older cross-server consent,
// including URLs that are not v1 links.
[[nodiscard]] UrlResult DecodeUrlForDispatch(ConfirmationGate &gate,
											 const QString &url);
[[nodiscard]] bool DispatchUrl(ConfirmationGate &gate, const QString &url,
							   UrlDispatchHandlers handlers,
							   const MTP::CustomServer *originatingPin
							   = nullptr);
void CancelPendingConsentForStartUrls(const QList<QUrl> &urls);
[[nodiscard]] bool DispatchUrl(const QString &url, UrlDispatchHandlers handlers,
							   const MTP::CustomServer *originatingPin
							   = nullptr);
[[nodiscard]] bool IsV1UrlCandidate(const QString &url);
[[nodiscard]] std::optional<QString> Encode(const Link &link);
[[nodiscard]] bool CanOpenOnDefaultServer(const Link &link);
[[nodiscard]] bool RequiresCrossServerConsent(const Link &link);
[[nodiscard]] std::optional<Type>
AccountDispatchForClick(const Link &link, const MTP::CustomServer &server);
template <typename Callback>
[[nodiscard]] bool RouteClick(const Link &link, const MTP::CustomServer &server,
							  Callback &&dispatch) {
	const auto type = AccountDispatchForClick(link, server);
	if (!type) {
		return false;
	}
	dispatch(*type, link);
	return true;
}
[[nodiscard]] QString LinkForPath(const QString &path,
								  const QString &internalLinksDomain,
								  bool allowHostlessV1);

} // namespace Core::FragmentLinkV1
