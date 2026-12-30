/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/weak_ptr.h"
#include "intro/intro_server_discovery.h"
#include "intro/intro_step.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/mtproto_dc_options.h"
#include "mtproto/mtproto_server_discovery.h"

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>

#include <memory>
#include <optional>
#include <string>
#include <utility>

class QNetworkAccessManager;
class QNetworkReply;
class QHostInfo;
class QTimer;

namespace Ui {
class FlatLabel;
class InputField;
class LinkButton;
class RoundButton;
class ScrollArea;
class VerticalLayout;
class GenericBox;
} // namespace Ui

namespace Intro {
namespace details {

class ServerWidgetDiscovery;

enum class ServerStepMode {
	Selection,
	SavedCustomServer,
	BrowserOnlyRefused,
	BrowserOnlyRefusedCustomServer,
	AuthorizedSession,
	AuthorizedCustomServer,
	Blocked,
	ReenrollmentPending,
};

[[nodiscard]] inline bool ServerStepLocked(ServerStepMode mode) {
	return (mode == ServerStepMode::Blocked)
		   || (mode == ServerStepMode::AuthorizedSession)
		   || (mode == ServerStepMode::AuthorizedCustomServer)
		   || (mode == ServerStepMode::ReenrollmentPending);
}

[[nodiscard]] inline bool ServerStepWasBrowserOnlyRefused(ServerStepMode mode) {
	return (mode == ServerStepMode::BrowserOnlyRefused)
		   || (mode == ServerStepMode::BrowserOnlyRefusedCustomServer);
}

[[nodiscard]] inline bool CanResumeSavedServer(ServerStepMode mode) {
	return !ServerStepLocked(mode) && !ServerStepWasBrowserOnlyRefused(mode);
}

inline void SubmitSavedServer(ServerStepMode mode,
							  Fn<void()> showBrowserOnlyError,
							  Fn<void()> continueToUsername) {
	if (ServerStepLocked(mode)) {
		return;
	}
	if (ServerStepWasBrowserOnlyRefused(mode)) {
		showBrowserOnlyError();
		return;
	}
	continueToUsername();
}

// A wipe marker left under a new account's data name blocks its session at
// restart, so nothing may resume the account until the marker is gone.
template <typename Store, typename Submit>
void SubmitAfterServerCleanup(const Store &store, Submit &&submit) {
	if (!store.staleServerRecordsPending()) {
		std::forward<Submit>(submit)();
	}
}

template <typename Show, typename Restart>
void ShowServerReenrollmentFailure(Show &&show, Restart &&restart) {
	std::forward<Show>(show)(
		[restart = std::forward<Restart>(restart)]() mutable { restart(); });
}

[[nodiscard]] inline bool ServerStepIsReadOnly(ServerStepMode mode) {
	return (mode == ServerStepMode::Blocked)
		   || (mode == ServerStepMode::ReenrollmentPending)
		   || (mode == ServerStepMode::AuthorizedCustomServer)
		   || (mode == ServerStepMode::SavedCustomServer);
}

[[nodiscard]] inline bool CanCommitServerSelection(ServerStepMode mode) {
	return !ServerStepLocked(mode)
		   && ((mode == ServerStepMode::Selection)
			   || ServerStepWasBrowserOnlyRefused(mode));
}

enum class ServerKeyCheck {
	Enroll,
	Match,
	Confirm,
	InvalidPresented,
	InvalidPinned,
};

[[nodiscard]] inline bool ServerKeyConfirmationRequired(ServerKeyCheck check) {
	return check == ServerKeyCheck::Confirm;
}

[[nodiscard]] inline bool
CanConfirmServerFingerprint(bool active, uint64 currentAttempt,
							uint64 confirmationAttempt) {
	return active && (currentAttempt == confirmationAttempt);
}

[[nodiscard]] inline ServerKeyCheck
CheckServerKey(const MTP::details::RSAPublicKey *accepted,
			   const MTP::details::RSAPublicKey *presented,
			   uint64 acceptedFingerprint = 0) {
	if (accepted && !accepted->valid()) {
		return ServerKeyCheck::InvalidPinned;
	} else if (!presented || !presented->valid()) {
		return ServerKeyCheck::InvalidPresented;
	} else if (!accepted) {
		return (acceptedFingerprint
				&& acceptedFingerprint != presented->fingerprint())
				   ? ServerKeyCheck::Confirm
				   : ServerKeyCheck::Enroll;
	}
	return (accepted->getN() == presented->getN()
			&& accepted->getE() == presented->getE())
			   ? ServerKeyCheck::Match
			   : ServerKeyCheck::Confirm;
}

// The record is read off the GUI thread, so the attempt that asked for it may
// be gone by the time it arrives.
template <typename Store, typename IsCurrent, typename Continue>
void LookupAcceptedServerKey(Store &store, const std::string &destination,
							 IsCurrent isCurrent, Continue next) {
	store.acceptedServerFingerprintAsync(
		destination, [isCurrent = std::move(isCurrent), next = std::move(next)](
						 std::optional<uint64> recorded) mutable {
			if (isCurrent()) {
				next(recorded);
			}
		});
}

struct SelectedServerKeyCheck {
	const MTP::details::RSAPublicKey *accepted = nullptr;
	ServerKeyCheck check = ServerKeyCheck::Enroll;
};

// A key the slot holds counts only for its own host and port. |recorded| is
// the key accepted for the selected server: zero for none, nullopt when it
// cannot be read, which must not turn into a first use.
[[nodiscard]] inline SelectedServerKeyCheck CheckSelectedServerKey(
	const MTP::details::RSAPublicKey *confirmed, const MTP::CustomServer &held,
	const MTP::CustomServer &selected, std::optional<uint64> recorded) {
	const auto own = MTP::CustomServerDestination(held)
					 == MTP::CustomServerDestination(selected);
	const auto accepted = confirmed ? confirmed
						  : own		? held.key.get()
									: nullptr;
	return {
		.accepted = accepted,
		.check = (!accepted && !recorded)
					 ? ServerKeyCheck::InvalidPinned
					 : CheckServerKey(accepted, selected.key.get(),
									  recorded.value_or(0)),
	};
}

// A confirmed or recorded key means the user accepted a server identity that
// nothing has signed in under yet, so a later change must be confirmable too.
[[nodiscard]] inline bool
CommitSelectedServer(MTP::DcOptions &options, const MTP::CustomServer &selected,
					 const MTP::details::RSAPublicKey *confirmed,
					 std::optional<uint64> recorded) {
	return (confirmed || recorded.value_or(0))
			   ? options.setCustomServerAfterKeyConfirmation(selected)
			   : options.setCustomServer(selected);
}

class ServerWidget final : public Step {
public:
	ServerWidget(
		QWidget *parent,
		not_null<Main::Account*> account,
		not_null<Data*> data);

	[[nodiscard]] bool hasBack() const override;

	[[nodiscard]] int nextButtonTop() const override;

	void setInnerFocus() override;
	void activate() override;
	void cancelled() override;
	void submit() override;

	[[nodiscard]] rpl::producer<QString> nextButtonText() const override;
	[[nodiscard]] QWidget *firstTabWidget() const override;
	[[nodiscard]] QWidget *lastTabWidget() const override;
	[[nodiscard]] QWidget *nextButtonFocusWidget() const override;

protected:
	void resizeEvent(QResizeEvent *e) override;

private:
	void layoutContent();
	void refreshMode();
	[[nodiscard]] ServerStepMode serverStepState() const;
	void setupSelection();
	void setupBound();
	void switchToBound();
	void switchToSelection();
	void holdContinueForServerCleanup();
	void showStaleMarkerFailure();
	void selectionChanged();
	void submitSelection();
	void beginPublicDiscovery();
	void beginLocalDiscovery();
	void startLocalDiscovery(const QList<QHostAddress> &addresses);
	void discoveryTimeout();
	void discoveryFinished(MTP::ServerDiscoveryResult result);
	void resolvePublicEndpoint(MTP::ServerDiscoveryResult result);
	void publicEndpointResolved(
		MTP::ServerDiscoveryResult result,
		const QHostInfo &info);
	void resolvePublicWebSocketEndpoint(MTP::ServerDiscoveryResult result);
	void publicWebSocketEndpointResolved(MTP::ServerDiscoveryResult result,
										 const QHostInfo &info);
	void discoveryFailed(bool connectionFailure);
	void resetAfterDiscoveryFailure(bool connectionFailure);
	void
	resetAfterDiscoveryFailure(ServerDiscoveryFailurePresentation presentation);
	void cancelDiscovery();
	void showStatus(const QString &text, bool error);
	void clearStatus();
	void announceStatus();
	void
	commitBinding(const MTP::ServerDiscoveryResult &result,
				  std::shared_ptr<const MTP::details::RSAPublicKey> confirmedKey
				  = nullptr);
	void finishBinding(const MTP::ServerDiscoveryResult &result,
					   const MTP::CustomServer &server,
					   const MTP::details::RSAPublicKey *confirmedKey,
					   std::optional<uint64> reaccepted);
	[[nodiscard]] QString
	selectionError(MTP::ServerSelectionStatus status) const;
	[[nodiscard]] bool readOnly() const;

	object_ptr<Ui::ScrollArea> _scroll;
	Ui::VerticalLayout *_content = nullptr;
	Ui::FlatLabel *_addressLabel = nullptr;
	Ui::InputField *_address = nullptr;
	Ui::FlatLabel *_status = nullptr;
	Ui::RoundButton *_continue = nullptr;
	Ui::FlatLabel *_savedAddressLabel = nullptr;
	Ui::FlatLabel *_savedAddress = nullptr;
	Ui::FlatLabel *_savedStatus = nullptr;
	Ui::RoundButton *_savedContinue = nullptr;
	Ui::LinkButton *_addAccount = nullptr;

	QNetworkAccessManager *_network = nullptr;
	QNetworkReply *_reply = nullptr;
	QByteArray _publicResponse;
	int _hostLookupId = -1;
	ServerWidgetDiscovery *_localDiscovery = nullptr;
	ServerDiscoveryFlow _discoveryFlow;
	QTimer *_deadline = nullptr;
	QByteArray _localNonce;
	std::optional<MTP::ServerDiscoveryAttempt> _discoveryAttempt;
	base::weak_qptr<Ui::GenericBox> _fingerprintBox;

	MTP::ServerSelectionCheck _selection;
	bool _readOnly = false;
	bool _connecting = false;
	bool _suppressChanges = false;
	uint64 _attempt = 0;
};

} // namespace details
} // namespace Intro
