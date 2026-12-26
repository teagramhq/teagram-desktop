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

#include "base/assertion.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace MTP {
struct CustomServer;
} // namespace MTP

namespace Core::FragmentLinkV1 {

inline const auto kDefaultServerHost = u"server.teagram.io"_q;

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

enum class ConfirmationPrompt : uchar {
	OtherServer,
	SameServer,
	SameServerInvite,
};

struct UrlResult {
	UrlStatus status = UrlStatus::NotV1;
	Link link;
};

class ConfirmationGate final {
  public:
	ConfirmationGate() = default;
	ConfirmationGate(const ConfirmationGate &) = delete;
	ConfirmationGate &operator=(const ConfirmationGate &) = delete;

	template <typename Show, typename Confirmed>
	void request(const Link &link, Show &&show, Confirmed &&confirmed) {
		cancel();
		const auto generation = ++_state->generation;
		const auto awaiting = std::make_shared<bool>(true);
		auto close = show(link, [state = _state, generation, link, awaiting,
								 confirmed = std::forward<Confirmed>(
									 confirmed)]() mutable {
			*awaiting = false;
			if (generation != state->generation) {
				return;
			}
			if (state->pending && state->pending->generation == generation) {
				state->pending.reset();
			}
			confirmed(link);
		});
		if (generation == _state->generation && *awaiting) {
			_state->pending = Pending{generation, std::move(close)};
		} else if (close) {
			close();
		}
	}

	void cancel() {
		++_state->generation;
		auto pending = std::exchange(_state->pending, std::nullopt);
		if (pending && pending->closer) {
			pending->closer();
		}
	}

  private:
	struct Pending final {
		std::uint64_t generation = 0;
		std::function<void()> closer;
	};

	struct State {
		std::uint64_t generation = 0;
		std::optional<Pending> pending;
	};

	std::shared_ptr<State> _state = std::make_shared<State>();
};

using ConsentResult = std::function<void()>;
using ConfirmationCloser = std::function<void()>;

class UrlDispatchHandlers final {
  public:
	using ShowConfirmation = std::function<ConfirmationCloser(
		const Link &, ConfirmationPrompt, ConsentResult)>;
	using OpenLink = std::function<void(const Link &)>;
	using ShowUnsupported = std::function<void()>;

	UrlDispatchHandlers(ShowConfirmation showOtherServerConfirmation,
						OpenLink openOtherServer, OpenLink openDefaultServer,
						OpenLink openSourceAccount)
		: UrlDispatchHandlers(std::move(showOtherServerConfirmation),
							  std::move(openOtherServer),
							  std::move(openDefaultServer),
							  std::move(openSourceAccount), [] {}) {}

	UrlDispatchHandlers(ShowConfirmation showOtherServerConfirmation,
						OpenLink openOtherServer, OpenLink openDefaultServer,
						OpenLink openSourceAccount,
						ShowUnsupported showUnsupported)
		: _showOtherServerConfirmation(std::move(showOtherServerConfirmation)),
		  _openOtherServer(std::move(openOtherServer)),
		  _openDefaultServer(std::move(openDefaultServer)),
		  _openSourceAccount(std::move(openSourceAccount)),
		  _showUnsupported(std::move(showUnsupported)) {
		Expects(_showOtherServerConfirmation != nullptr);
		Expects(_openOtherServer != nullptr);
		Expects(_openDefaultServer != nullptr);
		Expects(_openSourceAccount != nullptr);
		Expects(_showUnsupported != nullptr);
	}

  private:
	friend bool DispatchUrl(ConfirmationGate &gate, const QString &url,
							UrlDispatchHandlers handlers,
							const MTP::CustomServer *originatingPin);

	ShowConfirmation _showOtherServerConfirmation;
	OpenLink _openOtherServer;
	OpenLink _openDefaultServer;
	OpenLink _openSourceAccount;
	ShowUnsupported _showUnsupported;
};

[[nodiscard]] std::optional<Link> Decode(const QString &fragment);
[[nodiscard]] UrlResult DecodeUrl(const QString &url);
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
