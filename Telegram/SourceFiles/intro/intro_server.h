/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "intro/intro_step.h"
#include "intro/intro_server_discovery.h"
#include "mtproto/mtproto_server_discovery.h"

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>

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
} // namespace Ui

namespace Intro {
namespace details {

class ServerWidgetDiscovery;

struct ServerStepState {
	bool blocked = false;
	bool hasSession = false;
	bool hasCustomServer = false;
	bool browserOnlyServerRefused = false;
	bool serverReenrollmentPending = false;
};

[[nodiscard]] inline bool CanResumeSavedServer(const ServerStepState &state) {
	return !state.blocked && !state.hasSession
		   && !state.serverReenrollmentPending
		   && !state.browserOnlyServerRefused;
}

inline void SubmitSavedServer(const ServerStepState &state,
							  Fn<void()> showBrowserOnlyError,
							  Fn<void()> continueToUsername) {
	if (state.blocked || state.hasSession || state.serverReenrollmentPending) {
		return;
	}
	if (state.browserOnlyServerRefused) {
		showBrowserOnlyError();
		return;
	}
	continueToUsername();
}

template <typename Show, typename Restart>
void ShowServerReenrollmentFailure(Show &&show, Restart &&restart) {
	std::forward<Show>(show)(
		[restart = std::forward<Restart>(restart)]() mutable { restart(); });
}

[[nodiscard]] inline bool ServerStepIsReadOnly(const ServerStepState &state) {
	return state.blocked || state.serverReenrollmentPending
		   || (state.hasCustomServer
			   && (state.hasSession || !state.browserOnlyServerRefused));
}

[[nodiscard]] inline bool
CanCommitServerSelection(const ServerStepState &state) {
	return !state.blocked && !state.serverReenrollmentPending
		   && !state.hasSession
		   && (!state.hasCustomServer || state.browserOnlyServerRefused);
}

enum class ServerFingerprintCheck {
	Enroll,
	Match,
	Confirm,
	Refuse,
};

// The fingerprint this step has accepted: one confirmed in this step, else
// the pin the account already holds (including a pin copied from another
// account). Zero means there is no pin yet, which is an initial enrollment.
[[nodiscard]] inline uint64 AcceptedServerFingerprint(uint64 confirmed,
													  uint64 held) {
	return confirmed ? confirmed : held;
}

// A presented key of zero names no key at all, so it can never be enrolled
// or confirmed. Only an account with no pin may enroll without a prompt.
[[nodiscard]] inline ServerFingerprintCheck
CheckServerFingerprint(uint64 accepted, uint64 presented) {
	if (!presented) {
		return ServerFingerprintCheck::Refuse;
	} else if (!accepted) {
		return ServerFingerprintCheck::Enroll;
	}
	return (presented == accepted) ? ServerFingerprintCheck::Match
								   : ServerFingerprintCheck::Confirm;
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
	[[nodiscard]] ServerStepState serverStepState() const;
	void setupSelection();
	void setupBound();
	void switchToBound();
	void switchToSelection();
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
	void commitBinding(const MTP::ServerDiscoveryResult &result);
	[[nodiscard]] QString selectionError(
		MTP::ServerSelectionStatus status) const;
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

	MTP::ServerSelectionCheck _selection;
	bool _readOnly = false;
	bool _connecting = false;
	bool _suppressChanges = false;
	uint64 _attempt = 0;
};

} // namespace details
} // namespace Intro
