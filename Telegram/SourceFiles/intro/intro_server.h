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
#include "mtproto/mtproto_server_discovery.h"

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>

#include <optional>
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

struct ServerStepState {
	bool blocked = false;
	bool hasSession = false;
	bool hasCustomServer = false;
	bool browserOnlyServerRefused = false;
	bool serverReenrollmentPending = false;
};

[[nodiscard]] inline bool ServerStepLocked(const ServerStepState &state) {
	return state.blocked || state.hasSession || state.serverReenrollmentPending;
}

[[nodiscard]] inline bool CanResumeSavedServer(const ServerStepState &state) {
	return !ServerStepLocked(state) && !state.browserOnlyServerRefused;
}

inline void SubmitSavedServer(const ServerStepState &state,
							  Fn<void()> showBrowserOnlyError,
							  Fn<void()> continueToUsername) {
	if (ServerStepLocked(state)) {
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
	return !ServerStepLocked(state)
		   && (!state.hasCustomServer || state.browserOnlyServerRefused);
}

enum class ServerKeyCheck {
	Enroll,
	Match,
	Confirm,
	Refuse,
};

[[nodiscard]] inline bool ServerKeyConfirmationRequired(ServerKeyCheck check) {
	return check == ServerKeyCheck::Enroll || check == ServerKeyCheck::Confirm;
}

[[nodiscard]] inline bool
CanConfirmServerFingerprint(bool active, uint64 currentAttempt,
							uint64 confirmationAttempt) {
	return active && (currentAttempt == confirmationAttempt);
}

[[nodiscard]] inline ServerKeyCheck
CheckServerKey(const MTP::details::RSAPublicKey *accepted,
			   const MTP::details::RSAPublicKey *presented) {
	if (!presented || !presented->valid() || (accepted && !accepted->valid())) {
		return ServerKeyCheck::Refuse;
	} else if (!accepted) {
		return ServerKeyCheck::Enroll;
	}
	return (accepted->getN() == presented->getN()
			&& accepted->getE() == presented->getE())
			   ? ServerKeyCheck::Match
			   : ServerKeyCheck::Confirm;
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
	void commitBinding(const MTP::ServerDiscoveryResult &result,
					   const MTP::details::RSAPublicKey *confirmedKey
					   = nullptr);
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
