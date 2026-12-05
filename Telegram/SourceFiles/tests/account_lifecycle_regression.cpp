/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/account_lifecycle_regression.h"

#include "api/api_compose_with_ai.h"
#include "api/api_chat_filters.h"
#include "api/api_common.h"
#include "api/api_peer_photo.h"
#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/options.h"
#include "base/openssl_help.h"
#include "base/platform/base_platform_info.h"
#include "base/qthelp_regex.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "chat_helpers/tabbed_selector.h"
#include "boxes/about_box.h"
#include "boxes/add_contact_box.h"
#include "boxes/edit_privacy_box.h"
#include "boxes/peers/add_bot_to_chat_box.h"
#include "boxes/peers/add_participants_box.h"
#include "boxes/peers/edit_admin_rights_save.h"
#include "boxes/peers/edit_participant_box.h"
#include "boxes/peers/edit_peer_common.h"
#include "boxes/peers/edit_peer_info_box.h"
#include "boxes/peers/edit_peer_permissions_box.h"
#include "boxes/peer_list_box.h"
#include "boxes/language_box.h"
#include "boxes/star_gift_box.h"
#include "boxes/translate_box.h"
#include "calls/group/calls_group_common.h"
#include "calls/calls_call.h"
#include "calls/calls_instance.h"
#include "calls/calls_panel.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/core_settings.h"
#include "core/deep_links/deep_links_router.h"
#include "core/local_url_conversion.h"
#include "core/local_url_handlers.h"
#include "core/mac_protected_path_runtime.h"
#include "core/teagram_icon_choice.h"
#include "core/ui_stall_watchdog.h"
#include "crl/crl_on_main.h"
#include "crl/crl_semaphore.h"
#include "data/components/scheduled_messages.h"
#include "data/data_ai_compose_tones.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_cloud_themes.h"
#include "data/data_download_manager.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_drafts.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_history_messages.h"
#include "data/data_media_types.h"
#include "data/data_message_reaction_id.h"
#include "data/data_message_reactions.h"
#include "data/data_messages.h"
#include "data/data_peer_bot_command.h"
#include "data/data_peer_id.h"
#include "data/data_photo.h"
#include "data/data_saved_messages.h"
#include "data/data_search_controller.h"
#include "data/data_session.h"
#include "data/data_stories.h"
#include "data/data_types.h"
#include "data/data_user.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/stickers/data_stickers.h"
#include "data/data_username_policy.h"
#include "dialogs/dialogs_common.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/ui/dialogs_suggestions.h"
#include "export/export_controller.h"
#include "export/export_manager.h"
#include "export/view/export_view_panel_controller.h"
#include "history/admin_log/history_admin_log_inner.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_reply_markup.h"
#include "history/history_widget.h"
#include "history/view/history_view_chat_section.h"
#include "history/view/history_view_contact_status.h"
#include "history/view/history_view_top_bar_widget.h"
#include "history/view/history_view_translate_bar.h"
#include "history/view/history_view_translate_tracker.h"
#include "history/view/reactions/history_view_reactions_selector.h"
#include "info/peer_gifts/info_peer_gifts_common.h"
#include "info/profile/info_profile_badge.h"
#include "info/profile/info_profile_emoji_status_panel.h"
#include "info/profile/info_profile_top_bar.h"
#include "info/info_controller.h"
#include "info/info_layer_widget.h"
#include "info/info_section_widget.h"
#include "info/info_wrap_widget.h"
#include "inline_bots/bot_attach_web_view.h"
#include "intro/intro_server.h"
#include "intro/intro_server_discovery.h"
#include "intro/intro_widget.h"
#include "iv/iv_rich_page.h"
#include "lang/lang_keys.h"
#include "lang/translate_provider.h"
#include "logs.h"
#include "main/main_account.h"
#include "main/main_app_config.h"
#include "main/main_account_persistence.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwidget.h"
#include "main/session_feature_support.h"
#include "menu/menu_send.h"
#include "media/streaming/media_streaming_loader.h"
#include "media/streaming/media_streaming_reader.h"
#include "mtproto/details/mtproto_rsa_public_key.h"
#include "mtproto/facade.h"
#include "mtproto/mtproto_auth_key.h"
#include "mtproto/mtproto_config.h"
#include "mtproto/mtproto_response.h"
#include "mtproto/mtproto_server_enrollment.h"
#include "mtproto/sender.h"
#include "payments/payments_checkout_process.h"
#include "payments/payments_form.h"
#include "platform/platform_specific.h"
#include "platform/platform_translate_provider.h"
#include "settings/sections/settings_business.h"
#include "settings/sections/settings_credits.h"
#include "passport/passport_form_controller.h"
#include "settings/sections/settings_folders.h"
#include "settings/sections/settings_active_sessions.h"
#include "settings/sections/settings_calls.h"
#include "settings/sections/settings_information.h"
#include "settings/sections/settings_premium.h"
#include "settings/settings_builder.h"
#include "settings/settings_privacy_policy.h"
#include "spellcheck/platform/platform_language.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "storage/storage_domain.h"
#include "storage/storage_encryption.h"
#include "storage/streamed_file_downloader.h"
#include "styles/style_chat_helpers.h"
#include "test/test_widgets.h"
#include "ui/chat/group_call_bar.h"
#include "ui/chat/group_call_userpics.h"
#include "ui/controls/compose_ai_button_factory.h"
#include "ui/controls/userpic_button.h"
#include "ui/effects/animations.h"
#include "ui/image/image_location.h"
#include "ui/layers/box_layer_widget.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text.h"
#include "ui/text/text_entity.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/special_fields.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/menu/menu_item_base.h"
#include "ui/widgets/popup_menu.h"
#include "ui/click_handler.h"
#include "ui/item_text_options.h"
#include "ui/style/style_core_scale.h"
#include "ui/ui_utility.h"
#include "window/window_controller.h"
#include "window/window_main_menu.h"
#include "window/window_peer_menu.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"
#include "window/window_session_controller_link_info.h"

#include "styles/style_basic.h"
#include "styles/style_chat.h"
#include "styles/style_info.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDataStream>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QMimeData>
#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QSemaphore>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <QtGui/QAccessible>
#include <QtGui/QAction>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QKeySequence>
#include <QtGui/QMouseEvent>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>

#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/task_info.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#if !defined(Q_OS_WIN)
#include <execinfo.h>
#endif
#if !defined Q_OS_WIN && !defined Q_OS_MAC
#include <dlfcn.h>
#endif // !Q_OS_WIN && !Q_OS_MAC

namespace Tests {
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
class AccountLifecycleRegressionAccess {
  public:
	[[nodiscard]] static bool
	hasUnpublishedSession(const Main::Account &account) {
		return account._pendingSessionCreation && account._session;
	}
	static void triggerMtpGlobalFail(Main::Account &account) {
		account._mtp->triggerGlobalFailHandlerForRegressionTest();
	}
	static void resetAuthorizationKeys(Main::Account &account) {
		account.resetAuthorizationKeys();
	}
	[[nodiscard]] static bool restoredSession(const Main::Account &account) {
		return account._restoredSession;
	}
	[[nodiscard]] static bool
	initialRefreshAdmitted(const Main::Account &account) {
		const auto &config = *account._appConfig;
		return config._initialRefreshAdmittedForRegressionTest;
	}
	[[nodiscard]] static bool
	endpointVerificationPending(const Main::Account &account) {
		return account._mtpForEndpointVerification != nullptr;
	}
	[[nodiscard]] static bool
	endpointRefreshIdentityFailure(const Main::Account &account) {
		return account._serverEndpointRefreshIdentityFailure;
	}
	[[nodiscard]] static bool
	endpointRefreshRetryScheduled(const Main::Account &account) {
		return account._serverEndpointRefreshRetryTimer->isActive();
	}
	[[nodiscard]] static bool
	verifierUsesStoredFileKey(const Main::Account &account,
							  const MTP::AuthKeyPtr &expected) {
		if (!account._mtpForEndpointVerification || !expected) {
			return false;
		}
		const auto keys
			= account._mtpForEndpointVerification->getKeysForWrite();
		return ranges::any_of(keys, [&](const MTP::AuthKeyPtr &key) {
			return key && key->dcId() == expected->dcId()
				   && key->type() == MTP::AuthKey::Type::ReadFromFile
				   && key->equals(expected);
		});
	}
	static void cancelEndpointRefresh(Main::Account &account) {
		account.cancelServerEndpointRefresh();
	}
	[[nodiscard]] static bool discoverCurrentEndpoint(Main::Account &account) {
		if (!account._mtp) {
			return false;
		}
		const auto pin = account._mtp->dcOptions().customServer();
		if (!pin.key
			|| !account._endpointRefresh.begin(
				account.serverEndpointRefreshEligibility(pin), pin)) {
			return false;
		}
		if (!account._serverEndpointRefreshDiscovery) {
			account._serverEndpointRefreshDiscovery = std::make_unique<
				Intro::details::ServerEndpointRefreshDiscovery>();
		}
		auto result = MTP::ServerDiscoveryResult();
		result.status = MTP::ServerDiscoveryResponseStatus::Valid;
		const auto host = QString::fromStdString(
			pin.hostname.empty() ? pin.ip : pin.hostname);
		const auto endpointHost = pin.ipv6 ? (u"["_q + host + u"]"_q) : host;
		result.endpoint = endpointHost + u":"_q + QString::number(pin.port);
		result.webSocketEndpoint
			= QString::fromStdString(pin.webSocketEndpoint);
		result.webSocketOnly = pin.webSocketOnly;
		result.dcId = pin.dcId;
		result.key = *pin.key;
		result.policy = pin.discoveryPolicy;
		result.origin = QString::fromStdString(pin.discoveryOrigin);
		account.serverEndpointRefreshDiscovered(std::move(result));
		return true;
	}
	[[nodiscard]] static bool
	endpointRefreshPending(const Main::Account &account) {
		return account._endpointRefresh.hasOriginal();
	}
};

namespace {

auto gLifecycleWriteCounts = LifecycleWriteCountsForRegressionTest();
auto gAiComposeApplyRegressionCounts = AiComposeApplyRegressionCounts();
auto gCallStartRegressionSnapshot = CallStartRegressionSnapshot();
auto gCallStartRegressionIntercept = false;
auto gTranslationRpcCounts = TranslationRpcCountsForRegressionTest();
BoostRequestCaptureForRegressionTest *gBoostRequestCapture = nullptr;

enum class TranslationRpcRoleForRegressionTest {
	None,
	Stock,
	Custom,
};

auto gTranslationRpcRoleForRegressionTest
	= TranslationRpcRoleForRegressionTest::None;
auto gStockTranslationRpcCounts = TranslationRpcCountsForRegressionTest();
auto gCustomTranslationRpcCounts = TranslationRpcCountsForRegressionTest();
struct SettingsDeepLinkRouteEventForRegressionTest {
	const Window::SessionController *controller = nullptr;
	SettingsDeepLinkRouteForRegressionTest route
		= SettingsDeepLinkRouteForRegressionTest::MyProfile;
	bool informationFallback = false;
};
auto gSettingsDeepLinkRouteEvents
	= std::vector<SettingsDeepLinkRouteEventForRegressionTest>();
SettingsDeepLinkRequestCaptureForRegressionTest
	*gSettingsDeepLinkRequestCaptureForRegressionTest = nullptr;

struct CapturedChannelSaveRequest {
	mtpRequestId id = 0;
	mtpBuffer body;
	MTP::ResponseHandler callbacks;
};

struct ChannelSaveRequestCapture {
	not_null<MTP::Instance *> instance;
	std::vector<CapturedChannelSaveRequest> requests;
	bool peerPhotoUploadOnly = false;
	bool desktopScaleContactsOnly = false;
	bool desktopScaleDataQueriesOnly = false;
};

ChannelSaveRequestCapture *gChannelSaveRequestCapture = nullptr;

struct PaymentRequestCapture {
	not_null<MTP::Instance *> instance;
	std::vector<uint32> constructors;
};

PaymentRequestCapture *gPaymentRequestCapture = nullptr;

[[nodiscard]] bool CapturePaymentRequestForRegressionTest(
	not_null<MTP::Instance *> instance,
	const MTP::details::SerializedRequest &request) {
	const auto capture = gPaymentRequestCapture;
	if (!capture || capture->instance != instance) {
		return false;
	}
	auto body = mtpBuffer();
	request.write(body);
	if (body.isEmpty()) {
		return false;
	}
	const auto constructor = static_cast<uint32>(body.front());
	switch (constructor) {
	case mtpc_payments_getPaymentForm:
	case mtpc_payments_getPaymentReceipt:
	case mtpc_payments_validateRequestedInfo:
	case mtpc_payments_sendPaymentForm:
	case mtpc_payments_sendStarsForm:
	case mtpc_payments_getStarsStatus:
		capture->constructors.push_back(constructor);
		return true;
	default:
		return false;
	}
}

template <typename Request>
[[nodiscard]] bool ReplyToChannelSaveRequestForRegressionTest(
	ChannelSaveRequestCapture &capture, size_t index,
	const Request &expectedRequest,
	const typename Request::ResponseType &result) {
	if (capture.requests.size() != index + 1) {
		std::fprintf(stderr,
					 "Channel Save regression failed: request "
					 "%zu was missing or unexpected requests were sent.\n",
					 index);
		return false;
	}
	auto expectedBody = mtpBuffer();
	expectedRequest.write(expectedBody);
	auto &request = capture.requests[index];
	if (request.body != expectedBody || !request.callbacks.done) {
		std::fprintf(stderr,
					 "Channel Save regression failed: request "
					 "%zu had the wrong payload or no success handler.\n",
					 index);
		return false;
	}
	auto response = MTP::Response();
	response.requestId = request.id;
	result.write(response.reply);
	auto done = std::move(request.callbacks.done);
	if (!done(response)) {
		std::fprintf(stderr,
					 "Channel Save regression failed: response "
					 "%zu could not be parsed.\n",
					 index);
		return false;
	}
	return true;
}

template <typename Request>
[[nodiscard]] bool ReplyToCapturedRequestForRegressionTest(
	ChannelSaveRequestCapture &capture, size_t index,
	uint32 expectedConstructor, const typename Request::ResponseType &result) {
	if (capture.requests.size() != index + 1) {
		std::fprintf(stderr,
					 "Peer photo regression failed: request %zu was missing or "
					 "unexpected requests were sent.\n",
					 index);
		return false;
	}
	auto &request = capture.requests[index];
	if (request.body.isEmpty()
		|| static_cast<uint32>(request.body.front()) != expectedConstructor
		|| !request.callbacks.done) {
		std::fprintf(stderr,
					 "Peer photo regression failed: request %zu had the wrong "
					 "constructor or no success handler.\n",
					 index);
		return false;
	}
	auto response = MTP::Response();
	response.requestId = request.id;
	result.write(response.reply);
	auto done = std::move(request.callbacks.done);
	if (!done(response)) {
		std::fprintf(stderr,
					 "Peer photo regression failed: response %zu could not be "
					 "parsed.\n",
					 index);
		return false;
	}
	return true;
}

template <typename Request>
[[nodiscard]] bool FailChannelSaveRequestForRegressionTest(
	ChannelSaveRequestCapture &capture, size_t index,
	const Request &expectedRequest, const QString &errorType) {
	if (capture.requests.size() != index + 1) {
		std::fprintf(
			stderr,
			"Manage controls regression failed: save request %zu was missing "
			"or unexpected requests were sent.\n",
			index);
		return false;
	}
	auto expectedBody = mtpBuffer();
	expectedRequest.write(expectedBody);
	auto &request = capture.requests[index];
	if (request.body != expectedBody || !request.callbacks.fail) {
		std::fprintf(
			stderr,
			"Manage controls regression failed: save request %zu had the wrong "
			"payload or no error handler.\n",
			index);
		return false;
	}
	auto response = MTP::Response();
	response.requestId = request.id;
	const auto error
		= MTP::Error(MTP_rpc_error(MTP_int(400), MTP_string(errorType)));
	const auto fail = std::move(request.callbacks.fail);
	if (!fail(error, response)) {
		std::fprintf(stderr,
					 "Manage controls regression failed: save error %zu was "
					 "not handled.\n",
					 index);
		return false;
	}
	return true;
}

void IncrementTranslationRpcCountForRegressionTest(
	TranslationRpcCountsForRegressionTest &counts,
	TranslationRpcForRegressionTest operation) {
	switch (operation) {
	case TranslationRpcForRegressionTest::ChannelAutoTranslationToggle:
		++counts.channelAutoTranslationToggle;
		break;
	case TranslationRpcForRegressionTest::Text:
		++counts.text;
		break;
	case TranslationRpcForRegressionTest::Rich:
		++counts.rich;
		break;
	}
}

void ReportCallRegressionCheckpoint(const char *name) {
	std::fprintf(stderr, "Call regression checkpoint: %s\n", name);
	std::fflush(stderr);
}

} // namespace

class CallsInstanceRegressionAccess {
  public:
	[[nodiscard]] static Calls::Call *
	InstallStockCall(not_null<Calls::Instance *> instance,
					 not_null<UserData *> user) {
		if (instance->_currentCall || instance->_currentGroupCall
			|| instance->_startingGroupCall) {
			return nullptr;
		}
		auto call = std::make_unique<Calls::Call>(
			TestDelegate(), user, Calls::Call::Type::Outgoing, false);
		call->_state = Calls::Call::State::Established;
		instance->_currentCallPanel
			= std::make_unique<Calls::Panel>(call.get());
		instance->_currentCall = std::move(call);
		instance->_currentCallChanges.fire_copy(instance->_currentCall.get());
		return instance->_currentCall.get();
	}

	static void RemoveStockCall(not_null<Calls::Instance *> instance,
								not_null<Calls::Call *> call) {
		if (instance->_currentCall.get() == call.get()) {
			instance->_currentCallPanel->closeBeforeDestroy();
			instance->_currentCallPanel = nullptr;
			auto taken = base::take(instance->_currentCall);
			instance->_currentCallChanges.fire(nullptr);
			taken.reset();
		}
	}

	[[nodiscard]] static std::unique_ptr<Calls::Call>
	CreateIncomingCallForAnswerRegression(not_null<UserData *> user,
										  bool conferenceInvite) {
		auto call = conferenceInvite
						? std::make_unique<Calls::Call>(
							  TestDelegate(), user, CallId(3053), MsgId(3053),
							  std::vector<not_null<PeerData *>>(), false)
						: std::make_unique<Calls::Call>(
							  TestDelegate(), user, Calls::Call::Type::Incoming,
							  false);
		call->_state = Calls::Call::State::WaitingIncoming;
		call->_id = CallId(3053);
		call->_accessHash = 1;
		call->_gb = bytes::vector(1, gsl::byte{});
		return call;
	}

  private:
	class CallDelegate final : public Calls::Call::Delegate {
	  public:
		Calls::DhConfig getDhConfig() const override { return {}; }

		void callFinished(not_null<Calls::Call *>) override {}

		void callFailed(not_null<Calls::Call *>) override {}

		void callRedial(not_null<Calls::Call *>) override {}

		void callPlaySound(Calls::Call::Delegate::CallSound) override {}

		void callRequestPermissionsOrFail(Fn<void()> onSuccess, bool) override {
			RecordCallPermissionRequestForRegressionTest();
			onSuccess();
		}

		auto callGetVideoCapture(const QString &, bool)
			-> std::shared_ptr<tgcalls::VideoCaptureInterface> override {
			return nullptr;
		}
	};

	[[nodiscard]] static CallDelegate *TestDelegate() {
		static auto result = std::make_unique<CallDelegate>();
		return result.get();
	}
};

void ResetCallStartRegressionForTest() {
	gCallStartRegressionSnapshot = CallStartRegressionSnapshot();
}

void SetCallStartRegressionInterceptForTest(bool enabled) {
	gCallStartRegressionIntercept = enabled;
}

CallStartRegressionSnapshot GetCallStartRegressionSnapshotForTest() {
	return gCallStartRegressionSnapshot;
}

bool InterceptCallStartForRegressionTest(CallStartRegressionKind kind) {
	if (!gCallStartRegressionIntercept) {
		return false;
	}
	++gCallStartRegressionSnapshot.startPassed[static_cast<std::size_t>(kind)];
	return true;
}

void RecordCallUnavailableToastForRegressionTest(const Main::Session *session) {
	gCallStartRegressionSnapshot.unavailableToasts.push_back(session);
}

void RecordCallPermissionRequestForRegressionTest() {
	++gCallStartRegressionSnapshot.permissionRequests;
}

void RecordCallRpcForRegressionTest() {
	++gCallStartRegressionSnapshot.callRpcs;
}

bool InterceptCallRpcForRegressionTest() {
	if (!gCallStartRegressionIntercept) {
		return false;
	}
	RecordCallRpcForRegressionTest();
	return true;
}

void RecordVoiceChatLinkJoinAttemptForRegressionTest() {
	++gCallStartRegressionSnapshot.voiceChatLinkJoinAttempts;
}

void RecordCallActivationForRegressionTest() {
	++gCallStartRegressionSnapshot.activations;
}

void RecordCallLeavePromptForRegressionTest() {
	++gCallStartRegressionSnapshot.leavePrompts;
}

void RecordCallLinkChannelOpenedForRegressionTest(const PeerData *peer) {
	gCallStartRegressionSnapshot.navigationEvents.push_back(
		SessionNavigationRegressionEvent::ChannelOpened);
	gCallStartRegressionSnapshot.openedPeers.push_back(peer);
}

void RecordFeatureUnavailableToastForRegressionTest() {
	gCallStartRegressionSnapshot.navigationEvents.push_back(
		SessionNavigationRegressionEvent::FeatureUnavailableToast);
}

void RecordSettingsMyProfileRouteForRegressionTest(
	const Window::SessionController *controller, bool informationFallback) {
	gSettingsDeepLinkRouteEvents.push_back({
		controller,
		SettingsDeepLinkRouteForRegressionTest::MyProfile,
		informationFallback,
	});
}

void RecordSettingsDeepLinkRouteForRegressionTest(
	const Window::SessionController *controller,
	SettingsDeepLinkRouteForRegressionTest route) {
	gSettingsDeepLinkRouteEvents.push_back({
		controller,
		route,
		false,
	});
}

SettingsDeepLinkRouteCountsForRegressionTest
GetSettingsDeepLinkRouteCountsForRegressionTest(
	const Window::SessionController *controller) {
	auto result = SettingsDeepLinkRouteCountsForRegressionTest();
	for (const auto &event : gSettingsDeepLinkRouteEvents) {
		if (event.controller == controller) {
			if (event.route
				== SettingsDeepLinkRouteForRegressionTest::MyProfile) {
				++result.myProfileRoute;
				result.informationFallback += event.informationFallback;
			} else {
				const auto index = static_cast<std::size_t>(event.route) - 1;
				++result.messageRouteDispatches[index];
			}
		}
	}
	return result;
}

SettingsDeepLinkRequestCaptureForRegressionTest *
SetSettingsDeepLinkRequestCaptureForRegressionTest(
	SettingsDeepLinkRequestCaptureForRegressionTest *capture) {
	return std::exchange(gSettingsDeepLinkRequestCaptureForRegressionTest,
						 capture);
}

void RecordSettingsDeepLinkRequestForRegressionTest(
	not_null<MTP::Instance *> instance,
	const MTP::details::SerializedRequest &request) {
	const auto capture = gSettingsDeepLinkRequestCaptureForRegressionTest;
	if (!capture || (capture->instance != instance)) {
		return;
	}
	auto body = mtpBuffer();
	request.write(body);
	if (body.isEmpty()) {
		return;
	}
	switch (static_cast<uint32>(body.front())) {
	case mtpc_payments_getStarsTopupOptions:
		++capture->counts.starsTopupOptions;
		break;
	case mtpc_contacts_getBirthdays:
		++capture->counts.contactBirthdays;
		break;
	case mtpc_payments_getStarGifts:
		++capture->counts.starGifts;
		break;
	case mtpc_payments_getSavedStarGifts:
		++capture->counts.savedStarGifts;
		break;
	}
}

void RecordLifecycleWriteForRegressionTest(
		LifecycleWriteForRegressionTest operation) {
	switch (operation) {
	case LifecycleWriteForRegressionTest::AuthorizationSnapshot:
		++gLifecycleWriteCounts.authorizationSnapshot;
		break;
	case LifecycleWriteForRegressionTest::AuthorizationFailureFixtureConfig:
		++gLifecycleWriteCounts.authorizationFailureFixtureConfig;
		break;
	case LifecycleWriteForRegressionTest::AuthorizationFailureMarker:
		++gLifecycleWriteCounts.authorizationFailureMarker;
		break;
	case LifecycleWriteForRegressionTest::CustomServerBlockMarker:
		++gLifecycleWriteCounts.customServerBlockMarker;
		break;
	}
}

void ResetLifecycleWriteCountsForRegressionTest() {
	gLifecycleWriteCounts = LifecycleWriteCountsForRegressionTest();
}

LifecycleWriteCountsForRegressionTest
GetLifecycleWriteCountsForRegressionTest() {
	return gLifecycleWriteCounts;
}

void RecordAiComposeApplyRegressionEvent(AiComposeApplyRegressionEvent event) {
	switch (event) {
	case AiComposeApplyRegressionEvent::HistoryWidgetDraftRead:
		++gAiComposeApplyRegressionCounts.historyWidgetDraftReads;
		break;
	case AiComposeApplyRegressionEvent::ComposeControlsDraftRead:
		++gAiComposeApplyRegressionCounts.composeControlsDraftReads;
		break;
	case AiComposeApplyRegressionEvent::ApplyDispatched:
		++gAiComposeApplyRegressionCounts.applyDispatches;
		break;
	}
}

void ResetAiComposeApplyRegressionCounts() {
	gAiComposeApplyRegressionCounts = AiComposeApplyRegressionCounts();
}

AiComposeApplyRegressionCounts GetAiComposeApplyRegressionCounts() {
	return gAiComposeApplyRegressionCounts;
}

void RecordTranslationRpcForRegressionTest(
	TranslationRpcForRegressionTest operation) {
	IncrementTranslationRpcCountForRegressionTest(gTranslationRpcCounts,
												  operation);
	switch (gTranslationRpcRoleForRegressionTest) {
	case TranslationRpcRoleForRegressionTest::Stock:
		IncrementTranslationRpcCountForRegressionTest(
			gStockTranslationRpcCounts, operation);
		break;
	case TranslationRpcRoleForRegressionTest::Custom:
		IncrementTranslationRpcCountForRegressionTest(
			gCustomTranslationRpcCounts, operation);
		break;
	case TranslationRpcRoleForRegressionTest::None:
		break;
	}
}

void ResetTranslationRpcCountsForRegressionTest() {
	gTranslationRpcCounts = TranslationRpcCountsForRegressionTest();
	switch (gTranslationRpcRoleForRegressionTest) {
	case TranslationRpcRoleForRegressionTest::Stock:
		gStockTranslationRpcCounts = TranslationRpcCountsForRegressionTest();
		break;
	case TranslationRpcRoleForRegressionTest::Custom:
		gCustomTranslationRpcCounts = TranslationRpcCountsForRegressionTest();
		break;
	case TranslationRpcRoleForRegressionTest::None:
		break;
	}
}

TranslationRpcCountsForRegressionTest
GetTranslationRpcCountsForRegressionTest() {
	return gTranslationRpcCounts;
}

BoostRequestCaptureForRegressionTest *SetBoostRequestCaptureForRegressionTest(
	BoostRequestCaptureForRegressionTest *capture) {
	return std::exchange(gBoostRequestCapture, capture);
}

bool CaptureBoostRequestForRegressionTest(
	not_null<MTP::Instance *> instance,
	const MTP::details::SerializedRequest &request) {
	const auto capture = gBoostRequestCapture;
	if (!capture) {
		return false;
	}
	const auto i = std::find_if(
		capture->sessions.begin(), capture->sessions.end(),
		[&](const auto &session) { return session.instance == instance; });
	if (i == capture->sessions.end()) {
		return false;
	}
	auto body = mtpBuffer();
	request.write(body);
	if (body.isEmpty()) {
		return false;
	}
	switch (body.front()) {
	case mtpc_premium_getBoostsStatus:
		++i->boostsStatus;
		return true;
	case mtpc_premium_getMyBoosts:
		++i->myBoosts;
		return true;
	case mtpc_premium_applyBoost:
		++i->applyBoost;
		return true;
	default:
		return false;
	}
}

bool CaptureChannelSaveRequestForRegressionTest(
	not_null<MTP::Instance *> instance, int32 requestId,
	const MTP::details::SerializedRequest &request,
	MTP::ResponseHandler &callbacks) {
	if (CapturePaymentRequestForRegressionTest(instance, request)) {
		return true;
	}
	const auto capture = gChannelSaveRequestCapture;
	if (!capture || capture->instance != instance) {
		return false;
	}
	auto body = mtpBuffer();
	request.write(body);
	if (body.isEmpty()) {
		return false;
	}
	const auto constructor = static_cast<uint32>(body.front());
	if (capture->peerPhotoUploadOnly
		&& (constructor != mtpc_upload_saveFilePart)
		&& (constructor != mtpc_messages_editChatPhoto)) {
		return true;
	}
	if ((constructor == mtpc_contacts_getContacts)
		&& !capture->desktopScaleContactsOnly) {
		return false;
	}
	if (((constructor == mtpc_messages_getHistory)
		 || (constructor == mtpc_messages_searchGlobal))
		&& !capture->desktopScaleDataQueriesOnly) {
		return false;
	}
	switch (constructor) {
	case mtpc_channels_deactivateAllUsernames:
	case mtpc_channels_editTitle:
	case mtpc_channels_setDiscussionGroup:
	case mtpc_channels_toggleAutotranslation:
	case mtpc_channels_updatePaidMessagesPrice:
	case mtpc_messages_editChatAbout:
	case mtpc_account_setGlobalPrivacySettings:
	case mtpc_channels_getParticipant:
	case mtpc_messages_createChat:
	case mtpc_messages_getDialogs:
	case mtpc_messages_getHistory:
	case mtpc_messages_searchGlobal:
	case mtpc_contacts_getContacts:
	case mtpc_upload_saveFilePart:
	case mtpc_messages_editChatPhoto:
	case mtpc_updates_getDifference:
		capture->requests.push_back({
			.id = requestId,
			.body = std::move(body),
			.callbacks = std::move(callbacks),
		});
		return true;
	default:
		return false;
	}
}

[[nodiscard]] bool ReplyToReconnectDifferenceForRegressionTest(
	ChannelSaveRequestCapture &capture,
	const MTPupdates_Difference &difference) {
	if (capture.requests.size() != 1) {
		std::fprintf(
			stderr,
			"Reconnect difference regression failed: expected one captured "
			"getDifference request, got %zu.\n",
			capture.requests.size());
		return false;
	}
	auto &request = capture.requests.front();
	if (request.body.isEmpty()
		|| static_cast<uint32>(request.body.front())
			   != mtpc_updates_getDifference
		|| !request.callbacks.done) {
		std::fprintf(
			stderr,
			"Reconnect difference regression failed: captured request was not "
			"getDifference with a success callback.\n");
		return false;
	}
	auto response = MTP::Response();
	response.requestId = request.id;
	difference.write(response.reply);
	auto done = std::move(request.callbacks.done);
	if (!done(response)) {
		std::fprintf(
			stderr,
			"Reconnect difference regression failed: the difference response "
			"could not be parsed.\n");
		return false;
	}
	return true;
}

MainQueueBarrierResult
WaitForMainQueueBarrierForRegressionTest(int timeoutMilliseconds,
										 bool suppressCompletion) {
	Q_ASSERT(timeoutMilliseconds > 0 && timeoutMilliseconds <= 5000);
	struct State {
		QEventLoop *loop = nullptr;
		bool active = true;
		bool completed = false;
	};
	const auto state = std::make_shared<State>();
	auto loop = QEventLoop();
	state->loop = &loop;
	QTimer::singleShot(timeoutMilliseconds, &loop, &QEventLoop::quit);
	if (!suppressCompletion) {
		crl::on_main([state] {
			if (!state->active || state->completed || !state->loop) {
				return;
			}
			state->completed = true;
			state->loop->quit();
		});
	}
	if (!state->completed) {
		loop.exec();
	}
	state->active = false;
	state->loop = nullptr;
	return state->completed ? MainQueueBarrierResult::Completed
							: MainQueueBarrierResult::TimedOut;
}
#endif

namespace {

const char kRegressionServerKey[] = R"(-----BEGIN RSA PUBLIC KEY-----
MIIBCgKCAQEA6LszBcC1LGzyr992NzE0ieY+BSaOW622Aa9Bd4ZHLl+TuFQ4lo4g
5nKaMBwK/BIb9xUfg0Q29/2mgIR6Zr9krM7HjuIcCzFvDtr+L0GQjae9H0pRB2OO
62cECs5HKhT5DZ98K33vmWiLowc621dQuwKWSQKjWf50XYFw42h21P2KXUGyp2y/
+aEyZ+uVgLLQbRA1dEjSDZ2iGRy12Mk5gpYc397aYp438fsJoHIgJ2lgMv5h7WY9
t6N/byY9Nw9p21Og3AoXSL2q/2IJ1WRUhebgAdGVMlV1fkuOQoEzR7EdpqtQD9Cs
5+bfo3Nhmcyvk5ftB0WkJ9z6bNZ7yxrP8wIDAQAB
-----END RSA PUBLIC KEY-----)";

const char kRegressionOtherServerKey[] = R"(-----BEGIN RSA PUBLIC KEY-----
MIIBCgKCAQEAyMEdY1aR+sCR3ZSJrtztKTKqigvO/vBfqACJLZtS7QMgCGXJ6XIR
yy7mx66W0/sOFa7/1mAZtEoIokDP3ShoqF4fVNb6XeqgQfaUHd8wJpDWHcR2OFwv
plUUI1PLTktZ9uW2WE23b+ixNwJjJGwBDJPQEQFBE+vfmH0JP503wr5INS1poWg/
j25sIWeYPHYeOrFp/eXaqhISP6G+q2IeTaWTXpwZj4LzXq5YOpk4bYEQ6mvRq7D1
aHWfYmlEGepfaYR8Q0YqvvhYtMte3ITnuSJs171+GDqpdKcSwHnd6FudwGO4pcCO
j4WcDuXc2CTHgH8gFTNhp/Y8/SpDOhvn9QIDAQAB
-----END RSA PUBLIC KEY-----)";

[[nodiscard]] std::shared_ptr<MTP::details::RSAPublicKey>
RegressionServerKey() {
	return std::make_shared<MTP::details::RSAPublicKey>(bytes::make_span(
		kRegressionServerKey,
		sizeof(kRegressionServerKey) - 1));
}

using OnlineUpdateCounts = Api::Updates::OnlineUpdateCountsForRegressionTest;
using DeferredOnlineUpdatePhase
	= Api::Updates::DeferredOnlineUpdatePhaseForRegressionTest;
using DeferredOnlineUpdateDispatchCounts
	= Api::Updates::DeferredOnlineUpdateDispatchCountsForRegressionTest;
using DeferredOnlineUpdateMutation
	= Window::Controller::DeferredOnlineUpdateMutationForRegressionTest;

constexpr auto kDeferredSwitchDispatchDeadlineMs = 1000;
constexpr auto kDeferredSwitchDispatchQuietIntervalMs = 10;

class ScopedDeferredOnlineUpdatePhase final {
  public:
	explicit ScopedDeferredOnlineUpdatePhase(DeferredOnlineUpdatePhase phase)
		: _previous(
			  Api::Updates::deferredOnlineUpdatePhaseForRegressionTest()) {
		Api::Updates::setDeferredOnlineUpdatePhaseForRegressionTest(phase);
	}

	~ScopedDeferredOnlineUpdatePhase() { restore(); }

	void restore() {
		if (_active) {
			Api::Updates::setDeferredOnlineUpdatePhaseForRegressionTest(
				_previous);
			_active = false;
		}
	}

  private:
	DeferredOnlineUpdatePhase _previous;
	bool _active = true;
};

[[nodiscard]] int
SessionSwitchUpdateCountForTest(const OnlineUpdateCounts &counts) {
	return counts.switchInline + counts.switchDeferred;
}

struct SwitchUpdateExpectation {
	int inlineSwitch = 0;
	int deferredSwitch = 0;
};

enum class SwitchUpdateClassification {
	Matches,
	MissingDeferred,
	ExtraDeferred,
	InlineMismatch,
};

[[nodiscard]] OnlineUpdateCounts
OnlineUpdateDelta(const OnlineUpdateCounts &current,
				  const OnlineUpdateCounts &before) {
	return {
		current.total - before.total,
		current.other - before.other,
		current.switchInline - before.switchInline,
		current.switchDeferred - before.switchDeferred,
	};
}

[[nodiscard]] DeferredOnlineUpdateDispatchCounts
DeferredOnlineUpdateDispatchDelta(
	const DeferredOnlineUpdateDispatchCounts &current,
	const DeferredOnlineUpdateDispatchCounts &before) {
	return {
		current.setupEnqueued - before.setupEnqueued,
		current.setupExecuted - before.setupExecuted,
		current.closeSwitchEnqueued - before.closeSwitchEnqueued,
		current.closeSwitchExecuted - before.closeSwitchExecuted,
	};
}

[[nodiscard]] int DeferredOnlineUpdateDispatchOutstanding(
	const DeferredOnlineUpdateDispatchCounts &counts,
	DeferredOnlineUpdatePhase phase) {
	switch (phase) {
	case DeferredOnlineUpdatePhase::Setup:
		return counts.setupEnqueued - counts.setupExecuted;
	case DeferredOnlineUpdatePhase::CloseSwitch:
		return counts.closeSwitchEnqueued - counts.closeSwitchExecuted;
	}
	return 0;
}

void ReportDeferredOnlineUpdateDispatchCounts(
	const char *observation, const DeferredOnlineUpdateDispatchCounts &stock,
	const DeferredOnlineUpdateDispatchCounts &pinned) {
	const auto print = [](const char *role,
						  const DeferredOnlineUpdateDispatchCounts &counts) {
		std::fprintf(stderr,
					 " %s{setup_enqueued=%d setup_executed=%d setup_pending=%d "
					 "close_enqueued=%d close_executed=%d close_pending=%d}",
					 role, counts.setupEnqueued, counts.setupExecuted,
					 counts.setupEnqueued - counts.setupExecuted,
					 counts.closeSwitchEnqueued, counts.closeSwitchExecuted,
					 counts.closeSwitchEnqueued - counts.closeSwitchExecuted);
	};
	std::fprintf(stderr, "Deferred online callback provenance: observation=%s",
				 observation);
	print("stock", stock);
	print("pinned", pinned);
	std::fprintf(stderr, "\n");
}

void ReportDeferredOnlineUpdateDispatchDeltas(
	const char *observation, const DeferredOnlineUpdateDispatchCounts &stock,
	const DeferredOnlineUpdateDispatchCounts &pinned) {
	const auto print = [](const char *role,
						  const DeferredOnlineUpdateDispatchCounts &counts) {
		std::fprintf(stderr,
					 " %s{setup_enqueued=%d setup_executed=%d "
					 "close_enqueued=%d close_executed=%d}",
					 role, counts.setupEnqueued, counts.setupExecuted,
					 counts.closeSwitchEnqueued, counts.closeSwitchExecuted);
	};
	std::fprintf(stderr, "Deferred online callback delta: observation=%s",
				 observation);
	print("stock", stock);
	print("pinned", pinned);
	std::fprintf(stderr, "\n");
}

[[nodiscard]] bool
WaitForDeferredOnlineUpdateDispatchesToSettle(Main::Session &stock,
											  Main::Session &pinned,
											  DeferredOnlineUpdatePhase phase) {
	const auto settled = [&] {
		return DeferredOnlineUpdateDispatchOutstanding(
				   stock.updates()
					   .deferredOnlineUpdateDispatchCountsForRegressionTest(),
				   phase)
				   == 0
			   && DeferredOnlineUpdateDispatchOutstanding(
					  pinned.updates()
						  .deferredOnlineUpdateDispatchCountsForRegressionTest(),
					  phase)
					  == 0;
	};
	auto loop = QEventLoop();
	auto poll = QTimer();
	auto quiet = QTimer();
	auto deadline = QTimer();
	poll.setInterval(1);
	quiet.setSingleShot(true);
	deadline.setSingleShot(true);
	QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
		if (settled()) {
			if (!quiet.isActive()) {
				quiet.start(kDeferredSwitchDispatchQuietIntervalMs);
			}
		} else {
			quiet.stop();
		}
	});
	QObject::connect(&quiet, &QTimer::timeout, &loop, [&] {
		if (settled()) {
			loop.quit();
		}
	});
	QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
	poll.start();
	deadline.start(kDeferredSwitchDispatchDeadlineMs);
	loop.exec();
	poll.stop();
	quiet.stop();
	deadline.stop();
	const auto result = settled();
	if (!result) {
		std::fprintf(stderr,
					 "Deferred switch dispatch observation deadline expired: "
					 "deadline_ms=%d.\n",
					 kDeferredSwitchDispatchDeadlineMs);
	}
	return result;
}

[[nodiscard]] SwitchUpdateClassification
ClassifySwitchUpdateDelta(const OnlineUpdateCounts &delta,
						  SwitchUpdateExpectation expected) {
	if (delta.switchDeferred < expected.deferredSwitch) {
		return SwitchUpdateClassification::MissingDeferred;
	} else if (delta.switchDeferred > expected.deferredSwitch) {
		return SwitchUpdateClassification::ExtraDeferred;
	} else if (delta.switchInline != expected.inlineSwitch) {
		return SwitchUpdateClassification::InlineMismatch;
	}
	return SwitchUpdateClassification::Matches;
}

[[nodiscard]] const char *
SwitchUpdateClassificationName(SwitchUpdateClassification classification) {
	switch (classification) {
	case SwitchUpdateClassification::Matches:
		return "switch-causes-match";
	case SwitchUpdateClassification::MissingDeferred:
		return "missing-deferred-switch-dispatch";
	case SwitchUpdateClassification::ExtraDeferred:
		return "duplicate-or-misrouted-deferred-switch-dispatch";
	case SwitchUpdateClassification::InlineMismatch:
		return "inline-switch-dispatch-mismatch";
	}
	return "unknown-switch-update-classification";
}

[[nodiscard]] bool
ReportSwitchUpdateDeltas(const char *caseName, const OnlineUpdateCounts &stock,
						 SwitchUpdateExpectation stockExpected,
						 const OnlineUpdateCounts &pinned,
						 SwitchUpdateExpectation pinnedExpected,
						 const OnlineUpdateCounts *additional = nullptr,
						 const char *additionalName = nullptr,
						 SwitchUpdateExpectation additionalExpected = {}) {
	const auto stockClassification
		= ClassifySwitchUpdateDelta(stock, stockExpected);
	const auto pinnedClassification
		= ClassifySwitchUpdateDelta(pinned, pinnedExpected);
	const auto additionalClassification
		= additional
			  ? ClassifySwitchUpdateDelta(*additional, additionalExpected)
			  : SwitchUpdateClassification::Matches;
	const auto causesMatch
		= (stockClassification == SwitchUpdateClassification::Matches)
		  && (pinnedClassification == SwitchUpdateClassification::Matches)
		  && (additionalClassification == SwitchUpdateClassification::Matches);
	auto classification = stockClassification;
	if (classification == SwitchUpdateClassification::Matches) {
		classification = pinnedClassification;
	}
	if (classification == SwitchUpdateClassification::Matches) {
		classification = additionalClassification;
	}
	const auto name = (causesMatch
					   && (stock.other || pinned.other
						   || (additional && additional->other)))
						  ? "unrelated-extra-update"
						  : SwitchUpdateClassificationName(classification);
	const auto print = [](const char *role, const OnlineUpdateCounts &delta) {
		std::fprintf(stderr, " %s{inline=%d deferred=%d total=%d other=%d}",
					 role, delta.switchInline, delta.switchDeferred,
					 delta.total, delta.other);
	};
	std::fprintf(stderr, "Online update lifecycle: case=%s classification=%s",
				 caseName, name);
	print("stock", stock);
	print("pinned", pinned);
	if (additional) {
		print(additionalName ? additionalName : "additional", *additional);
	}
	std::fprintf(stderr, "\n");
	return causesMatch;
}

[[nodiscard]] bool WaitForDeferredSwitchUpdate(Main::Session &session,
											   int expectedCount) {
	auto currentCount = [&] {
		return session.updates()
			.onlineUpdateCountsForRegressionTest()
			.switchDeferred;
	};
	const auto before = currentCount();
	if (before < expectedCount) {
		auto loop = QEventLoop();
		auto poll = QTimer();
		poll.setInterval(1);
		QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
			if (currentCount() != before) {
				loop.quit();
			}
		});
		auto deadlineExpired = false;
		auto deadline = QTimer();
		deadline.setSingleShot(true);
		QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
			deadlineExpired = true;
			loop.quit();
		});
		poll.start();
		deadline.start(kDeferredSwitchDispatchDeadlineMs);
		loop.exec();
		poll.stop();
		if (deadlineExpired && currentCount() < expectedCount) {
			std::fprintf(stderr,
						 "Deferred switch observation deadline expired: "
						 "deadline_ms=%d.\n",
						 kDeferredSwitchDispatchDeadlineMs);
			return false;
		}
	}
	QCoreApplication::processEvents();
	return currentCount() >= expectedCount;
}

[[nodiscard]] bool RunDeferredSwitchMutationRegression(
	Window::Controller &primary, Main::Account &previous, Main::Account &shown,
	DeferredOnlineUpdateMutation mutation, const char *mutationName,
	const char *caseName, SwitchUpdateClassification expectedClassification) {
	const auto previousBefore
		= previous.session().updates().onlineUpdateCountsForRegressionTest();
	const auto shownBefore
		= shown.session().updates().onlineUpdateCountsForRegressionTest();
	primary.setDeferredOnlineUpdateMutationForRegressionTest(mutation);
	primary.showAccount(&shown);
	const auto previousAfterInline = OnlineUpdateDelta(
		previous.session().updates().onlineUpdateCountsForRegressionTest(),
		previousBefore);
	const auto shownAfterInline = OnlineUpdateDelta(
		shown.session().updates().onlineUpdateCountsForRegressionTest(),
		shownBefore);
	const auto inlineMatches = (primary.maybeSession() == &shown.session())
							   && (previousAfterInline.total == 0)
							   && (shownAfterInline.total == 1)
							   && (shownAfterInline.switchInline == 1)
							   && (shownAfterInline.switchDeferred == 0);
	QCoreApplication::processEvents();
	const auto deferredObserved = WaitForDeferredSwitchUpdate(
		previous.session(), previousBefore.switchDeferred + 1);
	const auto previousDelta = OnlineUpdateDelta(
		previous.session().updates().onlineUpdateCountsForRegressionTest(),
		previousBefore);
	const auto shownDelta = OnlineUpdateDelta(
		shown.session().updates().onlineUpdateCountsForRegressionTest(),
		shownBefore);
	const auto assertionAccepted = ReportSwitchUpdateDeltas(
		caseName, previousDelta, {0, 1}, shownDelta, {1, 0});
	const auto classification
		= ClassifySwitchUpdateDelta(previousDelta, {0, 1});
	const auto duplicate = mutation == DeferredOnlineUpdateMutation::Duplicate;
	const auto expectedCount = duplicate ? 2 : 0;
	const auto expectedObserved = duplicate;
	const auto failedAsExpected
		= !assertionAccepted && classification == expectedClassification
		  && previousDelta.switchDeferred == expectedCount
		  && deferredObserved == expectedObserved;
	std::fprintf(stderr,
				 "Deferred switch mutation evidence: mutation=%s assertion=%s "
				 "inline=%s event_loop=%s deferred=%d\n",
				 mutationName,
				 failedAsExpected ? "failed-as-expected" : "unexpected-result",
				 inlineMatches ? "passed" : "failed",
				 deferredObserved ? "dispatch-observed" : "dispatch-absent",
				 previousDelta.switchDeferred);
	return inlineMatches && failedAsExpected;
}

struct ProtectedCacheFixtures {
	QString root;
	QString cacheRoot;
	QString mediaCacheRoot;
	QString cacheLeaf;
	QString mediaCacheLeaf;
	QString openedCache;
	QString openedMediaCache;
	QString cleanupRoot;
	QString logWriteTarget;
};

[[nodiscard]] bool WriteFixtureFile(const QString &path,
									const QByteArray &bytes) {
	auto file = QFile(path);
	return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()
		   && file.flush();
}

[[nodiscard]] QByteArray SerializeRefusedDownloadHistory(const QString &path,
														 FullMsgId itemId) {
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_1);
	stream << qint32(1) << quint64(7) << qint32(Data::DownloadType::Document)
		   << qint64(1) << quint32(1) << quint64(itemId.peer.value)
		   << qint64(itemId.msg.bare) << quint64(0) << path;
	stream.device()->close();
	return result;
}

[[nodiscard]] bool
StoreRefusedDownloadHistory(not_null<Main::Account *> account,
							const QString &path, FullMsgId itemId) {
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		return true;
	}
	if (Core::MacProtectedPath::CheckExternalPath(
			Core::MacProtectedPath::Operation::Stat, path,
			"Tests::DownloadHistory::fixture")) {
		return false;
	}
	const auto serialized = SerializeRefusedDownloadHistory(path, itemId);
	const auto called = std::make_shared<bool>(false);
	account->local().updateDownloads([=] {
		*called = true;
		return serialized;
	});
	auto loop = QEventLoop();
	QTimer::singleShot(1500, &loop, &QEventLoop::quit);
	loop.exec();
	return *called && account->local().downloadsSerialized() == serialized;
}

[[nodiscard]] bool
RunRefusedDownloadHistoryRegression(not_null<Main::Session *> session,
									FullMsgId itemId) {
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		return true;
	}
	if (session->data().message(itemId)) {
		return false;
	}
	auto published = 0;
	auto lifetime = rpl::lifetime();
	Core::App().downloadManager().loadedAdded()
		| rpl::on_next(
			[&](not_null<const Data::DownloadedId *>) { ++published; },
			lifetime);
	auto loaded = 0;
	for (const auto entry : Core::App().downloadManager().loadedList()) {
		loaded += (entry->itemId == itemId);
	}
	return !published && !loaded;
}

[[nodiscard]] bool
SetProtectedCacheFixturePaths(ProtectedCacheFixtures *fixtures) {
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		return true;
	}
	const auto home = qEnvironmentVariable("TDESKTOP_MAC_PROFILE_TEST_HOME");
	if (home.isEmpty()) {
		return false;
	}
	fixtures->root = QDir(home).filePath(
		"Library/Group Containers/6N38VWS5BX.ru.keepcoder.Telegram/"
		"SyntheticStorageFixtures");
	fixtures->cacheRoot = fixtures->root + "/cache-root";
	fixtures->mediaCacheRoot = fixtures->root + "/media-cache-root";
	fixtures->cacheLeaf = fixtures->root + "/cache-leaf";
	fixtures->mediaCacheLeaf = fixtures->root + "/media-cache-leaf";
	fixtures->openedCache = fixtures->root + "/opened-cache";
	fixtures->openedMediaCache = fixtures->root + "/opened-media-cache";
	fixtures->cleanupRoot = fixtures->root + "/legacy-cleanup";
	fixtures->logWriteTarget = fixtures->root + "/log-write-target";
	return true;
}

[[nodiscard]] bool
RunOpenedLogDescriptorSymlinkRegression(const QString &protectedTarget,
										bool debug) {
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		return true;
	}
	auto logPath
		= QDir(Core::MacProtectedPath::ProfileRoot()).filePath("log.txt");
	if (debug) {
		if (!Logs::DebugEnabled()) {
			return false;
		}
		constexpr auto setup = "open debug descriptor setup";
		Logs::writeDebug(QString::fromLatin1(setup));
		const auto directory
			= QDir(Core::MacProtectedPath::ProfileRoot()).filePath("DebugLogs");
		logPath.clear();
		for (const auto &info : QDir(directory).entryInfoList(
				 QStringList() << "log_*.txt", QDir::Files)) {
			auto candidate = QFile(info.filePath());
			if (candidate.open(QIODevice::ReadOnly)
				&& candidate.readAll().contains(setup)) {
				if (!logPath.isEmpty()) {
					return false;
				}
				logPath = info.filePath();
			}
		}
	}
	const auto backupPath = logPath + ".opened-descriptor-regression";
	const auto logInfo = QFileInfo(logPath);
	if (!logInfo.isFile() || QFileInfo::exists(backupPath)) {
		return false;
	}
	const auto initialSize = logInfo.size();
	if (!QFile::rename(logPath, backupPath)) {
		return false;
	}
	auto moved = true;
	auto linked = false;
	const auto restore = gsl::finally([&] {
		if (linked) {
			QFile::remove(logPath);
		}
		if (moved) {
			QFile::rename(backupPath, logPath);
		}
	});
	if (!QFile::link(protectedTarget, logPath)) {
		return false;
	}
	linked = true;
	if (!QFileInfo(logPath).isSymLink()) {
		return false;
	}
	if (debug
		&& Core::MacProtectedPath::CheckPath(
			Core::MacProtectedPath::Operation::Write, logPath,
			"Tests::OpenedDebugLogDescriptor")) {
		return false;
	}
	const auto marker = debug ? "open debug descriptor write regression"
							  : "open main descriptor write regression";
	if (debug) {
		Logs::writeDebug(QString::fromLatin1(marker));
	} else {
		Logs::writeMain(QString::fromLatin1(marker));
	}
	if (!QFile::remove(logPath)) {
		return false;
	}
	linked = false;
	if (!QFile::rename(backupPath, logPath)) {
		return false;
	}
	moved = false;
	auto log = QFile(logPath);
	return log.open(QIODevice::ReadOnly) && log.seek(initialSize)
		   && log.readAll().contains(marker);
}

template <typename Predicate>
[[nodiscard]] bool WaitForRegressionCondition(Predicate condition,
											  int timeoutMs = 5000,
											  int pollIntervalMs = 10);

[[nodiscard]] bool RunPeerPhotoRemovalLifecycleRegression(
	not_null<Window::SessionController *> controller) {
	auto &session = controller->session();
	auto capture = ChannelSaveRequestCapture{
		.instance = &session.mtp(),
	};
	const auto restoreCapture = gsl::finally(
		[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
			gChannelSaveRequestCapture = previous;
		});

	const auto denied = session.data().chat(ChatId(1181));
	denied->setName(u"Restricted photo removal group"_q);
	denied->setLoadedStatus(PeerData::LoadedStatus::Normal);
	denied->setDefaultRestrictions(
		ChatRestrictions(ChatRestriction::ChangeInfo));
	const auto deniedPhotoId = PhotoId(118101);
	denied->setPhoto(MTP_chatPhoto(MTP_flags(0),
								   MTP_long(static_cast<int64>(deniedPhotoId)),
								   MTPbytes(), MTP_int(2)));
	const auto unloadedDeniedPhoto = session.data().photo(deniedPhotoId);
	if (!denied->usesCustomServer() || !denied->hasUserpic()
		|| denied->canEditInformation() || !unloadedDeniedPhoto->isNull()) {
		std::fprintf(
			stderr,
			"Peer photo removal regression failed: restricted fixture did not "
			"have an unloaded existing photo.\n");
		return false;
	}
	session.api().peerPhoto().clearChatPhoto(denied);
	QCoreApplication::processEvents();
	if (!capture.requests.empty() || !denied->hasUserpic()
		|| denied->userpicPhotoId() != deniedPhotoId) {
		std::fprintf(
			stderr,
			"Peer photo removal regression failed: denied member sent a "
			"removal request or lost the photo locally.\n");
		return false;
	}

	const auto chat = session.data().chat(ChatId(1182));
	chat->setName(u"Photo removal lifecycle group"_q);
	chat->setFlags(ChatDataFlag::Creator);
	chat->setLoadedStatus(PeerData::LoadedStatus::Normal);
	const auto photoId = PhotoId(118201);
	chat->setPhoto(MTP_chatPhoto(MTP_flags(0),
								 MTP_long(static_cast<int64>(photoId)),
								 MTPbytes(), MTP_int(2)));
	const auto unloadedPhoto = session.data().photo(photoId);
	if (!chat->usesCustomServer() || !chat->hasUserpic()
		|| !chat->canEditInformation() || !unloadedPhoto->isNull()) {
		std::fprintf(
			stderr,
			"Peer photo removal regression failed: creator fixture did not "
			"have an unloaded existing photo.\n");
		return false;
	}
	session.api().peerPhoto().clearChatPhoto(chat);
	QCoreApplication::processEvents();
	auto expectedRequest = mtpBuffer();
	MTPmessages_EditChatPhoto(chat->inputChat(), MTP_inputChatPhotoEmpty())
		.write(expectedRequest);
	if (capture.requests.size() != 1
		|| capture.requests.front().body != expectedRequest) {
		std::fprintf(
			stderr,
			"Peer photo removal regression failed: empty-photo request was "
			"missing or malformed.\n");
		return false;
	}
	const auto updatedChat = MTP_chat(
		MTP_flags(MTPDchat::Flag::f_creator),
		MTP_long(peerToChat(chat->id).bare),
		MTP_string(u"Photo removal lifecycle group"_q), MTP_chatPhotoEmpty(),
		MTP_int(1), MTP_int(1), MTP_int(2), MTPInputChannel(),
		MTPChatAdminRights(), MTPChatBannedRights());
	const auto reply = MTP_updates(
		MTP_vector<MTPUpdate>(), MTP_vector<MTPUser>(),
		MTP_vector<MTPChat>({updatedChat}), MTP_int(2), MTP_int(0));
	if (!ReplyToCapturedRequestForRegressionTest<MTPmessages_EditChatPhoto>(
			capture, 0, mtpc_messages_editChatPhoto, reply)
		|| chat->hasUserpic() || chat->userpicPhotoId()) {
		std::fprintf(
			stderr,
			"Peer photo removal regression failed: server confirmation did "
			"not clear the photo.\n");
		return false;
	}
	std::fprintf(
		stderr,
		"Peer photo removal regression passed: restricted requests were "
		"denied and the server response removed the existing photo.\n");
	return true;
}

[[nodiscard]] bool RunPeerPhotoUploadLifecycleRegression(
	not_null<Window::SessionController *> controller,
	bool expectServerConfirmation) {
	const auto chat = controller->session().data().chat(ChatId(1171));
	chat->setName(u"Photo upload lifecycle group"_q);
	chat->setFlags(ChatDataFlag::Creator);
	chat->setLoadedStatus(PeerData::LoadedStatus::Normal);
	const auto originalPhotoId = PhotoId(117100);
	const auto originalChat
		= MTP_chat(MTP_flags(MTPDchat::Flag::f_creator),
				   MTP_long(peerToChat(chat->id).bare),
				   MTP_string(u"Photo upload lifecycle group"_q),
				   MTP_chatPhoto(MTP_flags(0),
								 MTP_long(static_cast<int64>(originalPhotoId)),
								 MTPbytes(), MTP_int(2)),
				   MTP_int(1), MTP_int(1), MTP_int(2), MTPInputChannel(),
				   MTPChatAdminRights(), MTPChatBannedRights());
	controller->session().data().processChats(
		MTP_vector<MTPChat>({originalChat}));
	if (expectServerConfirmation) {
		chat->setDefaultRestrictions(
			ChatRestrictions(ChatRestriction::ChangeInfo));
		if (!chat->canEditInformation()) {
			std::fprintf(stderr, "Peer photo lifecycle regression failed: "
								 "creator lost photo edit "
								 "rights under default restrictions.\n");
			return false;
		}
	}
	if (chat->usesCustomServer() != expectServerConfirmation) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: account fixture did not "
			"match the expected upload completion behavior.\n");
		return false;
	}
	if (chat->userpicPhotoId() != originalPhotoId) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: original photo was not "
			"installed before replacement.\n");
		return false;
	}
	const auto peer = not_null<PeerData *>(static_cast<PeerData *>(&*chat));
	ChannelSaveRequestCapture capture{
		.instance = &controller->session().mtp(),
		.peerPhotoUploadOnly = true,
	};
	const auto restoreCapture = gsl::finally(
		[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
			gChannelSaveRequestCapture = previous;
		});
	const auto uploadedParts = [&] {
		return std::count_if(
			capture.requests.begin(), capture.requests.end(),
			[](const auto &entry) {
				return !entry.body.isEmpty()
					   && (static_cast<uint32>(entry.body.front())
						   == mtpc_upload_saveFilePart);
			});
	};
	auto previousImage = QImage(8, 8, QImage::Format_ARGB32_Premultiplied);
	previousImage.fill(Qt::red);
	controller->session().api().peerPhoto().upload(peer,
												   {std::move(previousImage)});
	if (!WaitForRegressionCondition([&] { return uploadedParts() >= 1; })) {
		std::fprintf(stderr,
					 "Peer photo lifecycle regression failed: the first "
					 "pending upload did not start.\n");
		return false;
	}
	auto supersededImage = QImage(8, 8, QImage::Format_ARGB32_Premultiplied);
	supersededImage.fill(Qt::yellow);
	controller->session().api().peerPhoto().upload(
		peer, {std::move(supersededImage)});
	if (!WaitForRegressionCondition([&] { return uploadedParts() >= 2; })) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: replacing a pending "
			"upload did not start.\n");
		return false;
	}
	const auto box = controller->window().show(
		object_ptr<EditPeerInfoBox>(controller->widget().get(), controller,
									peer),
		Ui::LayerOption::KeepOther, anim::type::normal);
	if (!box) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: edit box did not open.\n");
		return false;
	}
	const auto root = not_null<QWidget *>(box.get());
	const auto buttonRoot = not_null<QWidget *>(box->parentWidget());
	const auto photo = Test::FindFirst<Ui::UserpicButton>(root);
	auto save = static_cast<Ui::RoundButton *>(nullptr);
	for (const auto button : Test::FindAll<Ui::RoundButton>(buttonRoot)) {
		if (button->accessibilityName() == tr::lng_settings_save(tr::now)) {
			save = button;
			break;
		}
	}
	if (!photo || !save) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: photo or Save control was "
			"missing.\n");
		return false;
	}
	const auto photoId = PhotoId(117101);
	struct EditCloseState {
		bool editClosed = false;
		bool photoChangedBeforeClose = false;
	};
	const auto editCloseState = std::make_shared<EditCloseState>();
	QObject::connect(box.get(), &QObject::destroyed, [editCloseState, chat] {
		editCloseState->editClosed = true;
		editCloseState->photoChangedBeforeClose
			= (chat->userpicPhotoId() == photoId);
	});
	auto image = QImage(8, 8, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::blue);
	photo->showCustom(std::move(image));
	const auto replacementUploadIndex = uploadedParts();
	Test::Click(save);
	QCoreApplication::processEvents();
	if (!WaitForRegressionCondition(
			[&] { return uploadedParts() > replacementUploadIndex; })
		|| (!expectServerConfirmation
			&& !WaitForRegressionCondition([&] { return !box; }))) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: upload did not start or "
			"the stock editor did not close.\n");
		return false;
	}
	const auto editClosedBeforeConfirmation = !box;
	if (uploadedParts() != replacementUploadIndex + 1
		|| chat->userpicPhotoId() != originalPhotoId
		|| (expectServerConfirmation == editClosedBeforeConfirmation)) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: edit box did not follow "
			"the account's upload completion behavior "
			"(server_confirmation=%d closed=%d uploads_before=%zu "
			"uploads_after=%zu photo=%lld original=%lld).\n",
			expectServerConfirmation, editClosedBeforeConfirmation,
			size_t(replacementUploadIndex), size_t(uploadedParts()),
			static_cast<long long>(chat->userpicPhotoId()),
			static_cast<long long>(originalPhotoId));
		return false;
	}
	if (expectServerConfirmation) {
		auto failureAnimationWait = QElapsedTimer();
		failureAnimationWait.start();
		if (!WaitForRegressionCondition([&] {
				return failureAnimationWait.elapsed() >= st::radialDuration * 5;
			})
			|| !photo->pendingCustomUploadShownForRegressionTest()) {
			std::fprintf(stderr, "Peer photo lifecycle regression failed: "
								 "replacement preview or "
								 "upload progress disappeared while the "
								 "replacement was pending.\n");
			return false;
		}
		Test::Click(save);
		QCoreApplication::processEvents();
		if (!box || capture.requests.size() != replacementUploadIndex + 1
			|| chat->userpicPhotoId() != originalPhotoId) {
			std::fprintf(
				stderr,
				"Peer photo lifecycle regression failed: second Save closed "
				"the edit before the photo upload completed.\n");
			return false;
		}
	}
	if (!ReplyToCapturedRequestForRegressionTest<MTPupload_SaveFilePart>(
			capture, replacementUploadIndex, mtpc_upload_saveFilePart,
			MTP_boolTrue())
		|| !WaitForRegressionCondition([&] {
			   return capture.requests.size() == replacementUploadIndex + 2;
		   })) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: uploaded photo was not "
			"sent to the chat.\n");
		return false;
	}
	const auto editClosedBeforePhotoUpdate = !box;
	if ((expectServerConfirmation == editClosedBeforePhotoUpdate)
		|| chat->userpicPhotoId() != originalPhotoId
		|| static_cast<uint32>(
			   capture.requests[replacementUploadIndex + 1].body.front())
			   != mtpc_messages_editChatPhoto) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: edit box or photo state "
			"changed before the server photo update.\n");
		return false;
	}
	const auto updatedChatFlags
		= MTPDchat::Flags(0) | MTPDchat::Flag::f_creator
		  | (expectServerConfirmation ? MTPDchat::Flag::f_default_banned_rights
									  : MTPDchat::Flags(0));
	const auto updatedChat = MTP_chat(
		MTP_flags(updatedChatFlags), MTP_long(peerToChat(chat->id).bare),
		MTP_string(u"Photo upload lifecycle group"_q),
		MTP_chatPhoto(MTP_flags(0), MTP_long(static_cast<int64>(photoId)),
					  MTPbytes(), MTP_int(2)),
		MTP_int(1), MTP_int(1), MTP_int(2), MTPInputChannel(),
		MTPChatAdminRights(),
		expectServerConfirmation
			? MTPChatBannedRights(MTP_chatBannedRights(
				  MTP_flags(MTPDchatBannedRights::Flag::f_change_info),
				  MTP_int(0)))
			: MTPChatBannedRights());
	const auto reply = MTP_updates(
		MTP_vector<MTPUpdate>(), MTP_vector<MTPUser>(),
		MTP_vector<MTPChat>({updatedChat}), MTP_int(2), MTP_int(0));
	if (!ReplyToCapturedRequestForRegressionTest<MTPmessages_EditChatPhoto>(
			capture, replacementUploadIndex + 1, mtpc_messages_editChatPhoto,
			reply)) {
		return false;
	}
	if (chat->userpicPhotoId() != photoId) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: server photo update was "
			"not applied.\n");
		return false;
	}
	if (expectServerConfirmation
		&& !(chat->defaultRestrictions() & ChatRestriction::ChangeInfo)) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: synthetic server chat "
			"response did not preserve default_banned_rights.\n");
		return false;
	}
	if (expectServerConfirmation && !chat->canEditInformation()) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: creator lost photo edit "
			"rights after the server update.\n");
		return false;
	}
	if (!WaitForRegressionCondition([&] { return !box; })
		|| !editCloseState->editClosed
		|| (expectServerConfirmation
			&& !editCloseState->photoChangedBeforeClose)) {
		std::fprintf(
			stderr,
			"Peer photo lifecycle regression failed: server photo update was "
			"not applied before the edit closed.\n");
		return false;
	}
	std::fprintf(
		stderr, "Peer photo lifecycle regression passed: edit box followed the "
				"account's upload completion behavior.\n");
	return true;
}

[[nodiscard]] bool RunCreatedGroupPhotoUploadRegression(
	not_null<Window::SessionController *> controller) {
	const auto member = controller->session().data().userLoaded(UserId(2));
	if (!member || !controller->session().user()->usesCustomServer()) {
		std::fprintf(
			stderr,
			"Created group photo regression failed: pinned group fixture was "
			"unavailable.\n");
		return false;
	}
	const auto box = controller->window().show(
		object_ptr<GroupInfoBox>(controller->widget().get(), controller,
								 GroupInfoBox::Type::Group),
		Ui::LayerOption::KeepOther, anim::type::normal);
	if (!box) {
		std::fprintf(stderr, "Created group photo regression failed: create "
							 "box did not open.\n");
		return false;
	}
	const auto root = not_null<QWidget *>(box.get());
	const auto photo = Test::FindFirst<Ui::UserpicButton>(root);
	const auto title = Test::FindFirst<Ui::InputField>(root);
	auto next = static_cast<Ui::RoundButton *>(nullptr);
	for (const auto button :
		 Test::FindAll<Ui::RoundButton>(box->parentWidget())) {
		if (button->accessibilityName() == tr::lng_create_group_next(tr::now)) {
			next = button;
			break;
		}
	}
	if (!photo || !title || !next) {
		std::fprintf(
			stderr,
			"Created group photo regression failed: photo, title or Next "
			"control was missing.\n");
		return false;
	}
	const auto groupName = u"Created photo lifecycle group"_q;
	Test::Settle([&] { title->setText(groupName); });
	auto image = QImage(8, 8, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::green);
	photo->showCustom(std::move(image));
	Test::Click(next);
	const auto selection
		= Test::FindFirst<PeerListBox>(controller->widget().get());
	if (!selection) {
		std::fprintf(stderr, "Created group photo regression failed: member "
							 "selection did not open.\n");
		return false;
	}
	selection->peerListAddSelectedPeers(
		std::vector<not_null<PeerData *>>{member});
	auto create = static_cast<Ui::RoundButton *>(nullptr);
	for (const auto button :
		 Test::FindAll<Ui::RoundButton>(selection->parentWidget())) {
		if (button->accessibilityName()
			== tr::lng_create_group_create(tr::now)) {
			create = button;
			break;
		}
	}
	if (!create) {
		std::fprintf(stderr, "Created group photo regression failed: final "
							 "Create control was missing.\n");
		return false;
	}
	ChannelSaveRequestCapture capture{
		.instance = &controller->session().mtp(),
	};
	const auto restoreCapture = gsl::finally(
		[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
			gChannelSaveRequestCapture = previous;
		});
	Test::Click(create);
	if (!WaitForRegressionCondition(
			[&] { return capture.requests.size() == 1; })
		|| static_cast<uint32>(capture.requests.front().body.front())
			   != mtpc_messages_createChat) {
		std::fprintf(
			stderr,
			"Created group photo regression failed: group creation request "
			"did not start.\n");
		return false;
	}
	const auto chatId = ChatId(1172);
	const auto createdChat
		= MTP_chat(MTP_flags(MTPDchat::Flag::f_creator), MTP_long(chatId.bare),
				   MTP_string(groupName), MTP_chatPhotoEmpty(), MTP_int(1),
				   MTP_int(1), MTP_int(2), MTPInputChannel(),
				   MTPChatAdminRights(), MTPChatBannedRights());
	const auto createdUpdates = MTP_updates(
		MTP_vector<MTPUpdate>(), MTP_vector<MTPUser>(),
		MTP_vector<MTPChat>({createdChat}), MTP_int(2), MTP_int(0));
	const auto invitedUsers = MTP_messages_invitedUsers(
		createdUpdates, MTP_vector<MTPMissingInvitee>());
	if (!ReplyToCapturedRequestForRegressionTest<MTPmessages_CreateChat>(
			capture, 0, mtpc_messages_createChat, invitedUsers)
		|| box || !controller->session().data().chat(chatId)
		|| capture.requests.size() != 2
		|| static_cast<uint32>(capture.requests[1].body.front())
			   != mtpc_upload_saveFilePart) {
		std::fprintf(
			stderr,
			"Created group photo regression failed: selected photo was not "
			"uploaded after group creation.\n");
		return false;
	}
	if (!ReplyToCapturedRequestForRegressionTest<MTPupload_SaveFilePart>(
			capture, 1, mtpc_upload_saveFilePart, MTP_boolTrue())
		|| !WaitForRegressionCondition(
			[&] { return capture.requests.size() == 3; })
		|| static_cast<uint32>(capture.requests[2].body.front())
			   != mtpc_messages_editChatPhoto) {
		std::fprintf(stderr, "Created group photo regression failed: photo "
							 "update did not target "
							 "the created group.\n");
		return false;
	}
	const auto photoId = PhotoId(117201);
	const auto updatedChat = MTP_chat(
		MTP_flags(MTPDchat::Flag::f_creator), MTP_long(chatId.bare),
		MTP_string(groupName),
		MTP_chatPhoto(MTP_flags(0), MTP_long(static_cast<int64>(photoId)),
					  MTPbytes(), MTP_int(2)),
		MTP_int(1), MTP_int(1), MTP_int(2), MTPInputChannel(),
		MTPChatAdminRights(), MTPChatBannedRights());
	const auto photoUpdates = MTP_updates(
		MTP_vector<MTPUpdate>(), MTP_vector<MTPUser>(),
		MTP_vector<MTPChat>({updatedChat}), MTP_int(3), MTP_int(0));
	const auto created = controller->session().data().chat(chatId);
	if (!ReplyToCapturedRequestForRegressionTest<MTPmessages_EditChatPhoto>(
			capture, 2, mtpc_messages_editChatPhoto, photoUpdates)
		|| created->userpicPhotoId() != photoId) {
		std::fprintf(
			stderr,
			"Created group photo regression failed: uploaded photo was not "
			"applied to the created group.\n");
		return false;
	}
	std::fprintf(
		stderr,
		"Created group photo regression passed: selected image reached the "
		"created group.\n");
	return true;
}

[[nodiscard]] bool
RunLegacyCleanupSymlinkRegression(const ProtectedCacheFixtures &fixtures) {
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		return true;
	}
	const auto profile = Core::MacProtectedPath::ProfileRoot();
	const auto base = profile + "tdata/cleanup_regression";
	const auto original = base + ".original";
	const auto probeName = u"unrecognized-legacy-file"_q;
	const auto originalFile = original + '/' + probeName;
	const auto initialAlias = profile + "tdata/cleanup_initial";
	if (!QDir().mkpath(QFileInfo(initialAlias).absolutePath())
		|| !QFile::link(fixtures.cleanupRoot, initialAlias)) {
		return false;
	}
	struct InitialState {
		bool completed = false;
		bool collectorCalled = false;
	};
	const auto initialState = std::make_shared<InitialState>();
	const auto initialLoop = std::make_shared<QEventLoop>();
	const auto initialTimer = std::make_shared<QTimer>();
	initialTimer->setSingleShot(true);
	QObject::connect(initialTimer.get(), &QTimer::timeout, initialLoop.get(),
					 &QEventLoop::quit);
	Storage::ClearLegacyFilesGuarded(
		initialAlias + '/',
		[initialState](FnMut<void(::base::flat_set<QString> &&)> then) {
			initialState->collectorCalled = true;
			then({});
		},
		[=] {
			initialState->completed = true;
			initialLoop->quit();
		});
	if (!initialState->completed) {
		initialTimer->start(10000);
		initialLoop->exec();
	}
	initialTimer->stop();
	const auto initialRetained
		= initialState->completed && !initialState->collectorCalled;
	QFile::remove(initialAlias);
	if (!initialRetained) {
		return false;
	}

	if (!QDir().mkpath(base)
		|| !WriteFixtureFile(base + '/' + probeName, "legacy bytes")) {
		return false;
	}
	struct State {
		bool swapped = false;
		bool completed = false;
	};
	const auto state = std::make_shared<State>();
	const auto loop = std::make_shared<QEventLoop>();
	const auto timer = std::make_shared<QTimer>();
	timer->setSingleShot(true);
	QObject::connect(timer.get(), &QTimer::timeout, loop.get(),
					 &QEventLoop::quit);
	Storage::ClearLegacyFilesGuarded(
		base + '/',
		[=](FnMut<void(::base::flat_set<QString> &&)> then) mutable {
			state->swapped = QDir().rename(base, original)
							 && QFile::link(fixtures.cleanupRoot, base);
			then({});
		},
		[=] {
			state->completed = true;
			loop->quit();
		});
	if (!state->completed) {
		timer->start(10000);
		loop->exec();
	}
	timer->stop();
	auto originalContents = QFile(originalFile);
	const auto originalRetained = QFileInfo::exists(originalFile);
	return state->swapped && state->completed && originalRetained
		   && originalContents.open(QIODevice::ReadOnly)
		   && originalContents.readAll() == "legacy bytes"
		   && QFileInfo(base).isSymLink();
}

[[nodiscard]] std::shared_ptr<MTP::details::RSAPublicKey>
RegressionOtherServerKey() {
	return std::make_shared<MTP::details::RSAPublicKey>(bytes::make_span(
		kRegressionOtherServerKey, sizeof(kRegressionOtherServerKey) - 1));
}

[[nodiscard]] bool
ConfigurePinnedServer(not_null<Main::Account *> account,
					  std::shared_ptr<MTP::details::RSAPublicKey> key) {
	const auto configured
		= account->mtp().dcOptions().setCustomServer(MTP::CustomServer{
			.dcId = 2,
			.ip = "127.0.0.1",
			.port = 8443,
			.key = std::move(key),
		});
	return configured && account->local().writeMtpConfig(true);
}

[[nodiscard]] MTP::AuthKeyPtr RegressionAuthKey(int byte) {
	auto data = MTP::AuthKey::Data();
	std::fill(data.begin(), data.end(), static_cast<gsl::byte>(byte));
	return std::make_shared<MTP::AuthKey>(MTP::AuthKey::Type::Generated, 2,
										  data);
}

void AppendEndpointRefreshLength(QByteArray &target, quint32 value) {
	target.append(char(value >> 24));
	target.append(char(value >> 16));
	target.append(char(value >> 8));
	target.append(char(value));
}

void AppendEndpointRefreshLength(QByteArray &target, quint16 value) {
	target.append(char(value >> 8));
	target.append(char(value));
}

void AppendEndpointRefreshInt(QByteArray &target, uint32 value) {
	for (auto shift = 0; shift != 32; shift += 8) {
		target.append(char(value >> shift));
	}
}

void AppendEndpointRefreshLong(QByteArray &target, uint64 value) {
	for (auto shift = 0; shift != 64; shift += 8) {
		target.append(char(value >> shift));
	}
}

void AppendEndpointRefreshTlString(QByteArray &target,
								   const QByteArray &value) {
	Expects(value.size() < 254);
	const auto start = target.size();
	target.append(char(value.size()));
	target += value;
	while ((target.size() - start) % 4) {
		target.append(char(0));
	}
}

QByteArray EndpointRefreshVerifierConfig(bool authenticates,
										 uint32 thisDc = 2) {
	constexpr auto kBoolFalse = uint32(0xbc799737);
	constexpr auto kBoolTrue = uint32(0x997275b5);
	auto result = QByteArray();
	AppendEndpointRefreshInt(result, 0xcc1a241e);
	AppendEndpointRefreshInt(result, 0);
	AppendEndpointRefreshInt(result, uint32(base::unixtime::now()));
	AppendEndpointRefreshInt(result, uint32(base::unixtime::now() + 3600));
	AppendEndpointRefreshInt(result, authenticates ? kBoolFalse : kBoolTrue);
	AppendEndpointRefreshInt(result, thisDc);
	AppendEndpointRefreshInt(result, 0x1cb5c415);
	AppendEndpointRefreshInt(result, 1);
	AppendEndpointRefreshInt(result, 0x18b7a10d);
	AppendEndpointRefreshInt(result, 0);
	AppendEndpointRefreshInt(result, 2);
	AppendEndpointRefreshTlString(result, QByteArray("127.0.0.1"));
	AppendEndpointRefreshInt(result, 443);
	AppendEndpointRefreshTlString(result, QByteArray());
	for (const auto value : {
			 200,	  10000, 100,	 120000, 5000,	 30000,	 300000,
			 30000,	  1500,	 60000,	 10,	 172800, 172800, 172800,
			 2419200, 30,	 604800, 20000,	 90000,	 30000,	 10000,
		 }) {
		AppendEndpointRefreshInt(result, uint32(value));
	}
	AppendEndpointRefreshTlString(result, QByteArray());
	AppendEndpointRefreshInt(result, 1024);
	AppendEndpointRefreshInt(result, 4096);
	AppendEndpointRefreshInt(result, 4);
	return result;
}

uint32 EndpointRefreshReadInt(const char *data) {
	return uint32(uchar(data[0])) | (uint32(uchar(data[1])) << 8)
		   | (uint32(uchar(data[2])) << 16) | (uint32(uchar(data[3])) << 24);
}

uint64 EndpointRefreshReadLong(const char *data) {
	return uint64(EndpointRefreshReadInt(data))
		   | (uint64(EndpointRefreshReadInt(data + 4)) << 32);
}

std::optional<int> EndpointRefreshSkipTlString(const char *data, int size,
											   int offset) {
	if (offset < 0 || offset >= size) {
		return std::nullopt;
	}
	const auto first = uchar(data[offset]);
	auto header = 1;
	auto length = uint32(first);
	if (first == 254) {
		if (size - offset < 4) {
			return std::nullopt;
		}
		header = 4;
		length = uint32(uchar(data[offset + 1]))
				 | (uint32(uchar(data[offset + 2])) << 8)
				 | (uint32(uchar(data[offset + 3])) << 16);
	} else if (first == 255) {
		return std::nullopt;
	}
	const auto total = (header + length + 3U) & ~3U;
	if (total > uint32(size - offset)) {
		return std::nullopt;
	}
	return offset + int(total);
}

std::optional<int> EndpointRefreshSkipJsonValue(const char *data, int size,
												int offset, int depth) {
	if (depth > 8 || offset < 0 || size - offset < 4) {
		return std::nullopt;
	}
	constexpr auto kVector = uint32(0x1cb5c415);
	constexpr auto kJsonNull = uint32(0x3f6d7b68);
	constexpr auto kJsonBool = uint32(0xc7345e6a);
	constexpr auto kJsonNumber = uint32(0x2be0dfa4);
	constexpr auto kJsonString = uint32(0xb71e767a);
	constexpr auto kJsonArray = uint32(0xf7444763);
	constexpr auto kJsonObject = uint32(0x99c1d49d);
	constexpr auto kJsonObjectValue = uint32(0xc0de1bd9);
	switch (EndpointRefreshReadInt(data + offset)) {
	case kJsonNull:
		return offset + 4;
	case kJsonBool:
		return (size - offset >= 8) ? std::optional<int>(offset + 8)
									: std::nullopt;
	case kJsonNumber:
		return (size - offset >= 12) ? std::optional<int>(offset + 12)
									 : std::nullopt;
	case kJsonString:
		return EndpointRefreshSkipTlString(data, size, offset + 4);
	case kJsonArray:
	case kJsonObject: {
		const auto isObject
			= EndpointRefreshReadInt(data + offset) == kJsonObject;
		if (size - offset < 12
			|| EndpointRefreshReadInt(data + offset + 4) != kVector) {
			return std::nullopt;
		}
		auto position = offset + 12;
		const auto count = EndpointRefreshReadInt(data + offset + 8);
		if (count > uint32(size - position) / 4U) {
			return std::nullopt;
		}
		for (auto i = 0U; i != count; ++i) {
			if (isObject) {
				if (size - position < 4
					|| EndpointRefreshReadInt(data + position)
						   != kJsonObjectValue) {
					return std::nullopt;
				}
				const auto keyEnd
					= EndpointRefreshSkipTlString(data, size, position + 4);
				if (!keyEnd) {
					return std::nullopt;
				}
				position = *keyEnd;
			}
			const auto valueEnd
				= EndpointRefreshSkipJsonValue(data, size, position, depth + 1);
			if (!valueEnd) {
				return std::nullopt;
			}
			position = *valueEnd;
		}
		return position;
	}
	default:
		return std::nullopt;
	}
}

enum class EndpointRefreshRequestKind {
	Ping,
	Config,
};

struct EndpointRefreshRequest {
	EndpointRefreshRequestKind kind = EndpointRefreshRequestKind::Config;
	mtpMsgId messageId = 0;
	uint64 pingId = 0;
};

void EndpointRefreshDecodeRequestBody(
	const char *data, int size, mtpMsgId messageId,
	std::vector<EndpointRefreshRequest> &requests, int depth = 0) {
	if (depth > 8 || size < 4) {
		return;
	}
	constexpr auto kHelpGetConfig = uint32(0xc4f9186b);
	constexpr auto kPing = uint32(0x7abe77ec);
	constexpr auto kPingDelayDisconnect = uint32(0xf3427b8c);
	constexpr auto kInvokeAfterMsg = uint32(0xcb9f372d);
	constexpr auto kInvokeAfterMsgs = uint32(0x3dc4b4f0);
	constexpr auto kInitConnection = uint32(0xc1cd5ea9);
	constexpr auto kInputClientProxy = uint32(0x75588b3f);
	constexpr auto kInvokeWithLayer = uint32(0xda9b0d0d);
	constexpr auto kInvokeWithoutUpdates = uint32(0xbf9459b7);
	constexpr auto kInvokeWithTakeout = uint32(0xaca9fd2e);
	constexpr auto kVector = uint32(0x1cb5c415);
	const auto constructor = EndpointRefreshReadInt(data);
	if (constructor == kPing || constructor == kPingDelayDisconnect) {
		if (size >= ((constructor == kPing) ? 12 : 16)) {
			requests.push_back({
				.kind = EndpointRefreshRequestKind::Ping,
				.messageId = messageId,
				.pingId = EndpointRefreshReadLong(data + 4),
			});
		}
	} else if (constructor == kHelpGetConfig) {
		requests.push_back({
			.kind = EndpointRefreshRequestKind::Config,
			.messageId = messageId,
		});
	} else if (constructor == kInvokeWithLayer) {
		if (size >= 8) {
			EndpointRefreshDecodeRequestBody(data + 8, size - 8, messageId,
											 requests, depth + 1);
		}
	} else if (constructor == kInvokeAfterMsg) {
		if (size >= 12) {
			EndpointRefreshDecodeRequestBody(data + 12, size - 12, messageId,
											 requests, depth + 1);
		}
	} else if (constructor == kInvokeAfterMsgs) {
		if (size < 12 || EndpointRefreshReadInt(data + 4) != kVector) {
			return;
		}
		const auto count = EndpointRefreshReadInt(data + 8);
		const auto vectorSize = uint64(count) * 8;
		if (vectorSize <= uint64(size - 12)) {
			const auto offset = 12 + int(vectorSize);
			EndpointRefreshDecodeRequestBody(data + offset, size - offset,
											 messageId, requests, depth + 1);
		}
	} else if (constructor == kInitConnection) {
		if (size < 12) {
			return;
		}
		const auto flags = EndpointRefreshReadInt(data + 4);
		auto offset = 12;
		for (auto i = 0; i != 6; ++i) {
			const auto end = EndpointRefreshSkipTlString(data, size, offset);
			if (!end) {
				return;
			}
			offset = *end;
		}
		if (flags & 1) {
			if (size - offset < 4
				|| EndpointRefreshReadInt(data + offset) != kInputClientProxy) {
				return;
			}
			const auto addressEnd
				= EndpointRefreshSkipTlString(data, size, offset + 4);
			if (!addressEnd || size - *addressEnd < 4) {
				return;
			}
			offset = *addressEnd + 4;
		}
		if (flags & 2) {
			const auto paramsEnd
				= EndpointRefreshSkipJsonValue(data, size, offset, depth + 1);
			if (!paramsEnd) {
				return;
			}
			offset = *paramsEnd;
		}
		EndpointRefreshDecodeRequestBody(data + offset, size - offset,
										 messageId, requests, depth + 1);
	} else if (constructor == kInvokeWithoutUpdates) {
		EndpointRefreshDecodeRequestBody(data + 4, size - 4, messageId,
										 requests, depth + 1);
	} else if (constructor == kInvokeWithTakeout && size >= 12) {
		EndpointRefreshDecodeRequestBody(data + 12, size - 12, messageId,
										 requests, depth + 1);
	}
}

std::vector<EndpointRefreshRequest>
EndpointRefreshDecodeRequests(const QByteArray &plain) {
	auto result = std::vector<EndpointRefreshRequest>();
	if (plain.size() < 36) {
		return result;
	}
	const auto messageLength
		= int(EndpointRefreshReadInt(plain.constData() + 28));
	if (messageLength < 4 || messageLength > plain.size() - 32) {
		return result;
	}
	const auto body = plain.constData() + 32;
	constexpr auto kMessageContainer = uint32(0x73f1f8dc);
	if (EndpointRefreshReadInt(body) != kMessageContainer) {
		EndpointRefreshDecodeRequestBody(
			body, messageLength,
			EndpointRefreshReadLong(plain.constData() + 16), result);
		return result;
	}
	if (messageLength < 8) {
		return result;
	}
	auto offset = 8;
	const auto count = EndpointRefreshReadInt(body + 4);
	for (auto i = 0U; i != count && offset + 16 <= messageLength; ++i) {
		const auto id = EndpointRefreshReadLong(body + offset);
		const auto nestedLength
			= int(EndpointRefreshReadInt(body + offset + 12));
		offset += 16;
		if (nestedLength < 4 || nestedLength > messageLength - offset) {
			return {};
		}
		EndpointRefreshDecodeRequestBody(body + offset, nestedLength, id,
										 result);
		offset += nestedLength;
	}
	return result;
}

QByteArray EndpointRefreshTcpFrame(const QByteArray &packet) {
	Expects(!(packet.size() % 4));
	const auto words = uint32(packet.size() / 4);
	auto result = QByteArray();
	if (words < 0x7f) {
		result.append(char(words));
	} else {
		result.append(char(0x7f));
		result.append(char(words));
		result.append(char(words >> 8));
		result.append(char(words >> 16));
	}
	result += packet;
	return result;
}

bool TakeEndpointRefreshTcpFrame(QByteArray &buffer, QByteArray &packet) {
	if (buffer.isEmpty()) {
		return false;
	}
	const auto first = uchar(buffer[0]);
	const auto header = (first == 0x7f) ? 4 : 1;
	if (buffer.size() < header) {
		return false;
	}
	const auto words = (first == 0x7f) ? uint32(uchar(buffer[1]))
											 | (uint32(uchar(buffer[2])) << 8)
											 | (uint32(uchar(buffer[3])) << 16)
									   : uint32(first);
	const auto size = header + int(words * 4);
	if (!words || buffer.size() < size) {
		return false;
	}
	packet = buffer.mid(header, size - header);
	buffer.remove(0, size);
	return true;
}

QByteArray EndpointRefreshUnencryptedResponse(const QByteArray &body) {
	auto packet = QByteArray(8, char(0));
	AppendEndpointRefreshLong(packet, base::unixtime::mtproto_msg_id() | 1);
	AppendEndpointRefreshInt(packet, uint32(body.size()));
	packet += body;
	packet += QByteArray(16, char(0));
	return packet;
}

[[nodiscard]] QByteArray
EndpointRefreshDiscoveryResponse(const QByteArray &nonce) {
	const auto der = RegressionServerKey()->getSubjectPublicKeyInfo();
	auto result = QByteArray("telegramd-key-r1", 16) + nonce;
	AppendEndpointRefreshLength(result, quint32(6 + der.size()));
	AppendEndpointRefreshLength(result, quint32(2));
	AppendEndpointRefreshLength(result, quint16(der.size()));
	result += QByteArray(reinterpret_cast<const char *>(der.data()),
						 int(der.size()));
	return result;
}

class LocalEndpointRefreshDiscoveryStub final {
  public:
	LocalEndpointRefreshDiscoveryStub() {
		if (!_server.listen(QHostAddress(u"127.0.0.1"_q))) {
			return;
		}
		QObject::connect(
			&_server, &QTcpServer::newConnection, &_server, [this] {
				while (_server.hasPendingConnections()) {
					auto connection = std::make_shared<Connection>();
					connection->socket = _server.nextPendingConnection();
					_connections.push_back(connection);
					const auto socket = connection->socket;
					QObject::connect(socket, &QTcpSocket::readyRead, socket,
									 [this, connection] { read(connection); });
					QObject::connect(socket, &QTcpSocket::disconnected, socket,
									 [this, connection, socket] {
										 if (_verifierConnection.lock()
											 == connection) {
											 _verifierConnection.reset();
										 }
										 socket->deleteLater();
									 });
				}
			});
	}

	[[nodiscard]] bool listening() const { return _server.isListening(); }

	[[nodiscard]] quint16 port() const { return _server.serverPort(); }

	[[nodiscard]] bool splitDiscoveryRequestIsBuffered() {
		auto socket = QTcpSocket();
		socket.connectToHost(QHostAddress::LocalHost, port());
		if (!socket.waitForConnected(1000)) {
			return false;
		}
		const auto nonce = QByteArray(32, char(0x42));
		const auto request = QByteArray("telegramd-key-v1", 16) + nonce;
		const auto prefix = request.left(24);
		if (socket.write(prefix) != prefix.size()) {
			return false;
		}
		if (!WaitForRegressionCondition(
				[&] {
					return ranges::any_of(
						_connections, [&](const auto &connection) {
							return connection->kind == ConnectionKind::Discovery
								   && connection->incoming == prefix;
						});
				},
				1000, 1)) {
			return false;
		}
		const auto suffix = request.mid(prefix.size());
		if (socket.write(suffix) != suffix.size()) {
			return false;
		}
		const auto expected = EndpointRefreshDiscoveryResponse(nonce);
		return WaitForRegressionCondition(
				   [&] { return socket.bytesAvailable() >= expected.size(); },
				   1000, 1)
			   && (socket.readAll() == expected);
	}

	void setVerifierAuthKey(const MTP::AuthKeyPtr &key) {
		_verifierAuthKey = key;
	}

	[[nodiscard]] bool hasPendingVerifierConfig() const {
		const auto connection = _verifierConnection.lock();
		return connection && connection->pending.has_value()
			   && connection->socket
			   && connection->socket->state()
					  == QAbstractSocket::ConnectedState;
	}

	void replyToPendingVerifierConfig(bool authenticates) {
		_autoReply = authenticates;
		_authenticates = authenticates;
		if (const auto connection = _verifierConnection.lock()) {
			reply(connection, authenticates);
			_verifierConnection.reset();
		}
	}

	void replyToPendingVerifierConfigWithWrongKey() {
		_autoReply = false;
		_authenticates = false;
		if (const auto connection = _verifierConnection.lock()) {
			reply(connection, false, RegressionAuthKey(0x33));
			_verifierConnection.reset();
		}
	}

	void replyToPendingVerifierConfigWithWrongDc() {
		_autoReply = false;
		if (const auto connection = _verifierConnection.lock()) {
			reply(connection, true, nullptr, 3);
			_verifierConnection.reset();
		}
	}

	void deferVerifierReply() { _autoReply = false; }

	void reportConnectionState() const {
		for (auto i = 0; i != int(_connections.size()); ++i) {
			const auto &connection = _connections[i];
			std::fprintf(
				stderr,
				"Endpoint refresh fixture connection %d: kind=%d prefix=%lld "
				"received=%lld trace=[%s] "
				"incoming=%lld available=%lld pending=%d state=%d\n",
				i, int(connection->kind),
				static_cast<long long>(connection->startPrefix.size()),
				static_cast<long long>(connection->received),
				connection->trace.constData(),
				static_cast<long long>(connection->incoming.size()),
				static_cast<long long>(
					connection->socket ? connection->socket->bytesAvailable()
									   : -1),
				connection->pending.has_value() ? 1 : 0,
				connection->socket ? int(connection->socket->state()) : -1);
		}
	}

	[[nodiscard]] bool originalEndpointUnreachable() const {
		auto socket = QTcpSocket();
		socket.connectToHost(QHostAddress::LocalHostIPv6, port());
		return !socket.waitForConnected(100);
	}

	[[nodiscard]] bool configureOriginalPin(
		not_null<Main::Account *> account,
		const std::shared_ptr<MTP::details::RSAPublicKey> &key) const {
		const auto selection = MTP::CheckServerSelection(
			u"127.0.0.1:"_q + QString::number(port()));
		if (!selection.valid()) {
			return false;
		}
		const auto configured
			= account->mtp().dcOptions().setCustomServer(MTP::CustomServer{
				.dcId = 2,
				.ip = "::1",
				.port = int(port()),
				.ipv6 = true,
				.key = key,
				.serverSelection = selection.normalizedSelection.toStdString(),
				.discoveryPolicy = selection.policy,
				.discoveryOrigin
				= (u"local:"_q + selection.normalizedSelection).toStdString(),
			});
		return configured && account->local().writeMtpConfig(true);
	}

	[[nodiscard]] bool
	restoreOriginalPin(not_null<Main::Account *> account,
					   const MTP::CustomServer &moved,
					   const MTP::CustomServer &stale) const {
		return account->mtp().dcOptions().refreshCustomServerEndpoint(moved,
																	  stale)
			   && account->local().writeMtpConfig(true);
	}

	void close() {
		_server.close();
		for (const auto &connection : _connections) {
			if (connection->socket) {
				connection->socket->abort();
			}
		}
	}

	~LocalEndpointRefreshDiscoveryStub() { close(); }

  private:
	enum class ConnectionKind {
		Unknown,
		Discovery,
		Mtproto,
	};

	struct PendingConfig {
		uint64 serverSalt = 0;
		uint64 sessionId = 0;
		mtpMsgId requestId = 0;
	};

	struct Connection {
		QPointer<QTcpSocket> socket;
		ConnectionKind kind = ConnectionKind::Unknown;
		QByteArray startPrefix;
		bool startPrefixRead = false;
		qint64 received = 0;
		QByteArray trace;
		QByteArray incoming;
		std::array<uchar, 32> clientToServerKey = {};
		std::array<uchar, 32> serverToClientKey = {};
		MTP::CTRState clientToServerState;
		MTP::CTRState serverToClientState;
		std::optional<PendingConfig> pending;
	};

	void read(const std::shared_ptr<Connection> &connection) {
		if (!connection->socket) {
			return;
		}
		if (connection->kind == ConnectionKind::Unknown) {
			if (connection->socket->bytesAvailable() < 16) {
				return;
			}
			connection->kind = connection->socket->peek(16).left(16)
									   == QByteArray("telegramd-key-v1", 16)
								   ? ConnectionKind::Discovery
								   : ConnectionKind::Mtproto;
		}
		if (connection->kind == ConnectionKind::Discovery) {
			connection->incoming += connection->socket->readAll();
			if (connection->incoming.size() >= 48) {
				connection->socket->write(EndpointRefreshDiscoveryResponse(
					connection->incoming.mid(16, 32)));
				connection->socket->disconnectFromHost();
			}
			return;
		}
		readMtproto(connection, connection->socket->readAll());
	}

	void readMtproto(const std::shared_ptr<Connection> &connection,
					 QByteArray data) {
		if (!connection->startPrefixRead) {
			connection->startPrefix += data;
			if (connection->startPrefix.size() < 64) {
				return;
			}
			connection->startPrefixRead = true;
			const auto prefix = connection->startPrefix.left(64);
			data = connection->startPrefix.mid(64);
			connection->startPrefix.clear();
			memcpy(connection->clientToServerKey.data(), prefix.constData() + 8,
				   connection->clientToServerKey.size());
			memcpy(connection->clientToServerState.ivec,
				   prefix.constData() + 40,
				   sizeof(connection->clientToServerState.ivec));
			auto reversed = std::array<uchar, 48>();
			memcpy(reversed.data(), prefix.constData() + 8, reversed.size());
			std::reverse(reversed.begin(), reversed.end());
			memcpy(connection->serverToClientKey.data(), reversed.data(),
				   connection->serverToClientKey.size());
			memcpy(connection->serverToClientState.ivec,
				   reversed.data() + connection->serverToClientKey.size(),
				   sizeof(connection->serverToClientState.ivec));
			auto skipped = QByteArray(64, char(0));
			MTP::aesCtrEncrypt(bytes::make_detached_span(skipped),
							   connection->clientToServerKey.data(),
							   &connection->clientToServerState);
		}
		if (data.isEmpty()) {
			return;
		}
		MTP::aesCtrEncrypt(bytes::make_detached_span(data),
						   connection->clientToServerKey.data(),
						   &connection->clientToServerState);
		connection->received += data.size();
		connection->incoming += data;
		while (true) {
			auto packet = QByteArray();
			if (!TakeEndpointRefreshTcpFrame(connection->incoming, packet)) {
				return;
			}
			processPacket(connection, packet);
		}
	}

	void processPacket(const std::shared_ptr<Connection> &connection,
					   const QByteArray &packet) {
		if (packet.size() < 20 || (packet.size() % 4)) {
			connection->trace += 's' + QByteArray::number(packet.size());
			return;
		}
		if (!EndpointRefreshReadLong(packet.constData())) {
			connection->trace += 'q';
			respondToFakePq(connection, packet);
			return;
		}
		if (!_verifierAuthKey || packet.size() < 40
			|| EndpointRefreshReadLong(packet.constData())
				   != _verifierAuthKey->keyId()) {
			connection->trace += 'k';
			return;
		}
		const auto encryptedSize = packet.size() - 24;
		if (encryptedSize <= 0 || (encryptedSize % 16)) {
			connection->trace += 'e' + QByteArray::number(encryptedSize);
			return;
		}
		auto messageKey = MTPint128();
		memcpy(&messageKey, packet.constData() + 8, sizeof(messageKey));
		auto aesKey = MTPint256();
		auto aesIv = MTPint256();
		_verifierAuthKey->prepareAES(messageKey, aesKey, aesIv, true);
		auto plain = QByteArray(encryptedSize, Qt::Uninitialized);
		MTP::aesIgeDecryptRaw(packet.constData() + 24, plain.data(),
							  uint32(encryptedSize), &aesKey, &aesIv);
		const auto requests = EndpointRefreshDecodeRequests(plain);
		if (requests.empty()) {
			auto first = uint32(0);
			if (plain.size() >= 36) {
				first = EndpointRefreshReadInt(plain.constData() + 32);
			}
			connection->trace += 'n' + QByteArray::number(plain.size()) + ':'
								 + QByteArray::number(first, 16) + ' ';
			return;
		}
		const auto serverSalt = EndpointRefreshReadLong(plain.constData());
		const auto sessionId = EndpointRefreshReadLong(plain.constData() + 8);
		for (const auto &request : requests) {
			if (request.kind == EndpointRefreshRequestKind::Ping) {
				connection->trace += 'p';
				replyToPing(connection, serverSalt, sessionId,
							request.messageId, request.pingId);
			} else {
				connection->trace += 'g';
				connection->pending = PendingConfig{
					.serverSalt = serverSalt,
					.sessionId = sessionId,
					.requestId = request.messageId,
				};
				if (!_autoReply) {
					const auto current = _verifierConnection.lock();
					if (!current || !current->socket
						|| current->socket->state()
							   != QAbstractSocket::ConnectedState) {
						_verifierConnection = connection;
					}
				}
				if (_autoReply) {
					reply(connection, _authenticates);
				}
			}
		}
	}

	void respondToFakePq(const std::shared_ptr<Connection> &connection,
						 const QByteArray &request) {
		if (request.size() < 40
			|| EndpointRefreshReadInt(request.constData() + 20) != 0x60469778) {
			return;
		}
		auto body = QByteArray();
		AppendEndpointRefreshInt(body, 0x05162463);
		body += request.mid(24, 16);
		body += QByteArray(16, char(0x22));
		AppendEndpointRefreshTlString(body, QByteArray(1, char(1)));
		AppendEndpointRefreshInt(body, 0x1cb5c415);
		AppendEndpointRefreshInt(body, 1);
		AppendEndpointRefreshLong(body, 0);
		sendPacket(connection, EndpointRefreshUnencryptedResponse(body));
	}

	void reply(const std::shared_ptr<Connection> &connection,
			   bool authenticates, MTP::AuthKeyPtr encryptionKey = nullptr,
			   uint32 thisDc = 2) {
		if (!connection->pending || !connection->socket
			|| connection->socket->state() != QAbstractSocket::ConnectedState
			|| !_verifierAuthKey) {
			return;
		}
		if (!encryptionKey) {
			encryptionKey = _verifierAuthKey;
		}
		const auto pending = *connection->pending;
		connection->pending.reset();
		auto body = QByteArray();
		AppendEndpointRefreshInt(body, 0xf35c6d01);
		AppendEndpointRefreshLong(body, pending.requestId);
		body += EndpointRefreshVerifierConfig(authenticates, thisDc);
		sendEncryptedResponse(connection, pending.serverSalt, pending.sessionId,
							  body, encryptionKey, _verifierAuthKey->keyId());
	}

	void replyToPing(const std::shared_ptr<Connection> &connection,
					 uint64 serverSalt, uint64 sessionId, mtpMsgId requestId,
					 uint64 pingId) {
		auto body = QByteArray();
		AppendEndpointRefreshInt(body, 0x347773c5);
		AppendEndpointRefreshLong(body, requestId);
		AppendEndpointRefreshLong(body, pingId);
		sendEncryptedResponse(connection, serverSalt, sessionId, body);
	}

	void sendEncryptedResponse(const std::shared_ptr<Connection> &connection,
							   uint64 serverSalt, uint64 sessionId,
							   const QByteArray &body) {
		if (!_verifierAuthKey) {
			return;
		}
		sendEncryptedResponse(connection, serverSalt, sessionId, body,
							  _verifierAuthKey, _verifierAuthKey->keyId());
	}

	void sendEncryptedResponse(const std::shared_ptr<Connection> &connection,
							   uint64 serverSalt, uint64 sessionId,
							   const QByteArray &body,
							   const MTP::AuthKeyPtr &encryptionKey,
							   uint64 advertisedKeyId) {
		if (!connection->socket || !encryptionKey) {
			return;
		}
		auto plain = QByteArray();
		AppendEndpointRefreshLong(plain, serverSalt);
		AppendEndpointRefreshLong(plain, sessionId);
		AppendEndpointRefreshLong(plain, base::unixtime::mtproto_msg_id() | 1);
		AppendEndpointRefreshInt(plain, 1);
		AppendEndpointRefreshInt(plain, uint32(body.size()));
		plain += body;
		auto padding = (16 - (plain.size() % 16)) % 16;
		if (padding < 12) {
			padding += 16;
		}
		plain += QByteArray(padding, char(0));
		auto hashInput = QByteArray(32 + plain.size(), Qt::Uninitialized);
		memcpy(hashInput.data(), encryptionKey->partForMsgKey(false), 32);
		memcpy(hashInput.data() + 32, plain.constData(), plain.size());
		const auto hash = openssl::Sha256(
			bytes::make_span(static_cast<const QByteArray &>(hashInput)));
		auto messageKey = MTPint128();
		memcpy(&messageKey, hash.data() + 8, sizeof(messageKey));
		auto aesKey = MTPint256();
		auto aesIv = MTPint256();
		encryptionKey->prepareAES(messageKey, aesKey, aesIv, false);
		auto encrypted = QByteArray(plain.size(), Qt::Uninitialized);
		MTP::aesIgeEncryptRaw(plain.constData(), encrypted.data(),
							  uint32(plain.size()), &aesKey, &aesIv);
		auto packet = QByteArray();
		AppendEndpointRefreshLong(packet, advertisedKeyId);
		packet += QByteArray(reinterpret_cast<const char *>(&messageKey),
							 sizeof(messageKey));
		packet += encrypted;
		sendPacket(connection, packet);
	}

	void sendPacket(const std::shared_ptr<Connection> &connection,
					const QByteArray &packet) {
		if (!connection->socket) {
			return;
		}
		auto wire = EndpointRefreshTcpFrame(packet);
		MTP::aesCtrEncrypt(bytes::make_detached_span(wire),
						   connection->serverToClientKey.data(),
						   &connection->serverToClientState);
		connection->socket->write(wire);
	}

	QTcpServer _server;
	std::vector<std::shared_ptr<Connection>> _connections;
	std::weak_ptr<Connection> _verifierConnection;
	MTP::AuthKeyPtr _verifierAuthKey;
	bool _autoReply = false;
	bool _authenticates = false;
};

[[nodiscard]] bool AccountEndpointRefreshWaitsForStoredProof(
	not_null<Main::Account *> account,
	LocalEndpointRefreshDiscoveryStub &discovery,
	const MTP::AuthKeyPtr &storedAuthKey) {
	const auto fail = [](const char *reason) {
		std::fprintf(stderr, "Endpoint refresh regression failed: %s\n",
					 reason);
		return false;
	};
	auto &mtp = account->mtp();
	const auto original = mtp.dcOptions().customServer();
	discovery.setVerifierAuthKey(storedAuthKey);
	if (!discovery.listening() || !discovery.originalEndpointUnreachable()
		|| !account->sessionExists()
		|| !AccountLifecycleRegressionAccess::restoredSession(*account)
		|| !storedAuthKey) {
		return fail("fixture, restored session, or stored key was unavailable");
	}
	AccountLifecycleRegressionAccess::cancelEndpointRefresh(*account);
	if (!mtp.isServerEnrollmentNetworkAllowed()) {
		mtp.resume();
	}
	if (!mtp.isServerEnrollmentNetworkAllowed()) {
		return fail("the original account instance did not resume");
	}
	const auto restore = gsl::finally([&] {
		AccountLifecycleRegressionAccess::cancelEndpointRefresh(*account);
		const auto current = mtp.dcOptions().customServer();
		if (!MTP::SameCustomServerPin(original, current)
			&& mtp.dcOptions().refreshCustomServerEndpoint(current, original)) {
			static_cast<void>(account->local().writeMtpConfig(true));
		}
		if (!mtp.isServerEnrollmentNetworkAllowed()) {
			mtp.resume();
		}
	});
	auto callbackCount = 0;
	auto failureCount = 0;
	const auto acceptedRequestId = mtp.send(
		MTPhelp_GetConfig(),
		[&](const MTP::Response &) {
			++callbackCount;
			return true;
		},
		[&](const MTP::Error &, const MTP::Response &) {
			++failureCount;
			return true;
		});
	const auto cancelAcceptedRequest = gsl::finally([&] {
		if (mtp.hasCallback(acceptedRequestId)) {
			mtp.cancel(acceptedRequestId);
		}
	});
	if (!mtp.hasCallback(acceptedRequestId)) {
		return fail("the original request was not accepted");
	}
	const auto requestRefresh = [&] {
		const auto reached = WaitForRegressionCondition([&] {
			return AccountLifecycleRegressionAccess::
					   endpointVerificationPending(*account)
				   && discovery.hasPendingVerifierConfig();
		});
		if (!reached) {
			std::fprintf(
				stderr,
				"Endpoint refresh verifier state: account=%d network=%d "
				"candidate=%d\n",
				AccountLifecycleRegressionAccess::endpointVerificationPending(
					*account),
				mtp.isServerEnrollmentNetworkAllowed(),
				mtp.dcOptions().customServer().ip == "127.0.0.1");
			discovery.reportConnectionState();
		}
		return reached;
	};
	const auto pausedRequestIsRefused = [&] {
		auto failures = 0;
		auto sender = MTP::Sender(&mtp);
		const auto requestId
			= sender.request(MTPupdates_GetState())
				  .fail([&](const MTP::Error &error) {
					  if (MTP::IsServerEnrollmentPausedError(error)) {
						  ++failures;
					  }
				  })
				  .send();
		const auto queued = sender.pending(requestId);
		QCoreApplication::processEvents();
		return queued && !sender.pending(requestId) && failures == 1;
	};
	const auto storedKeyIsRetained = [&] {
		const auto keys = mtp.getKeysForWrite();
		return ranges::any_of(keys, [&](const MTP::AuthKeyPtr &key) {
			return key && key->dcId() == storedAuthKey->dcId()
				   && key->type() == MTP::AuthKey::Type::ReadFromFile
				   && key->equals(storedAuthKey);
		});
	};
	const auto retryRefresh = [&] {
		AccountLifecycleRegressionAccess::cancelEndpointRefresh(*account);
		mtp.resume();
		return mtp.isServerEnrollmentNetworkAllowed() && requestRefresh()
			   && !mtp.isServerEnrollmentNetworkAllowed()
			   && mtp.hasCallback(acceptedRequestId) && callbackCount == 0
			   && AccountLifecycleRegressionAccess::verifierUsesStoredFileKey(
				   *account, storedAuthKey)
			   && pausedRequestIsRefused();
	};
	auto verificationTimeout = QElapsedTimer();
	verificationTimeout.start();
	if (!requestRefresh() || mtp.isServerEnrollmentNetworkAllowed()
		|| !mtp.hasCallback(acceptedRequestId) || callbackCount != 0
		|| !MTP::SameCustomServerPin(original, mtp.dcOptions().customServer())
		|| !AccountLifecycleRegressionAccess::verifierUsesStoredFileKey(
			*account, storedAuthKey)
		|| !pausedRequestIsRefused()) {
		return fail(
			"initial verifier did not pause requests and retain the pin");
	}
	discovery.replyToPendingVerifierConfigWithWrongKey();
	if (!WaitForRegressionCondition(
			[&] {
				return !AccountLifecycleRegressionAccess::
					endpointVerificationPending(*account);
			},
			20'000, 10)
		|| verificationTimeout.elapsed() < 14'000
		|| mtp.isServerEnrollmentNetworkAllowed()
		|| !mtp.hasCallback(acceptedRequestId) || callbackCount != 0
		|| !MTP::SameCustomServerPin(original, mtp.dcOptions().customServer())
		|| !storedKeyIsRetained() || !pausedRequestIsRefused()) {
		return fail("an undecryptable proof changed the pin, key, or requests");
	}
	AccountLifecycleRegressionAccess::cancelEndpointRefresh(*account);
	if (!AccountLifecycleRegressionAccess::discoverCurrentEndpoint(*account)
		|| !AccountLifecycleRegressionAccess::endpointVerificationPending(
			*account)
		|| !AccountLifecycleRegressionAccess::endpointRefreshPending(*account)
		|| mtp.isServerEnrollmentNetworkAllowed()
		|| !mtp.hasCallback(acceptedRequestId) || callbackCount != 0
		|| !MTP::SameCustomServerPin(original, mtp.dcOptions().customServer())
		|| !storedKeyIsRetained() || !pausedRequestIsRefused()) {
		return fail("rediscovering the original endpoint skipped its proof "
					"while paused");
	}
	if (!retryRefresh()) {
		return fail("the retry did not wait for a second proof");
	}
	const auto keysBeforeChange = mtp.getKeysForWrite();
	const auto originalKey
		= ranges::find_if(keysBeforeChange, [&](const auto &key) {
			  return key && key->dcId() == storedAuthKey->dcId()
					 && key->equals(storedAuthKey);
		  });
	if (originalKey == keysBeforeChange.end()) {
		return fail("the proof key disappeared before verification");
	}
	const auto changedKey = RegressionAuthKey(0x55);
	mtp.dcPersistentKeyChanged(original.dcId, changedKey);
	discovery.replyToPendingVerifierConfig(true);
	if (!WaitForRegressionCondition([&] {
			return !AccountLifecycleRegressionAccess::
				endpointVerificationPending(*account);
		})
		|| mtp.isServerEnrollmentNetworkAllowed()
		|| !MTP::SameCustomServerPin(original, mtp.dcOptions().customServer())
		|| !mtp.hasCallback(acceptedRequestId) || callbackCount != 0
		|| !pausedRequestIsRefused()) {
		return fail("a proof for a replaced key changed or resumed the pin");
	}
	const auto changedKeys = mtp.getKeysForWrite();
	if (!ranges::any_of(changedKeys, [&](const auto &key) {
			return key && key->dcId() == original.dcId
				   && key->equals(changedKey);
		})) {
		return fail("the replaced auth key was not retained");
	}
	mtp.dcPersistentKeyChanged(original.dcId, *originalKey);
	discovery.deferVerifierReply();
	if (!retryRefresh()) {
		return fail("the restored key did not start a new proof");
	}
	discovery.replyToPendingVerifierConfig(true);
	if (!WaitForRegressionCondition([&] {
			const auto moved = mtp.dcOptions().customServer();
			return !AccountLifecycleRegressionAccess::
					   endpointVerificationPending(*account)
				   && mtp.isServerEnrollmentNetworkAllowed()
				   && moved.ip == "127.0.0.1" && !moved.ipv6
				   && moved.port == int(discovery.port());
		})) {
		return fail("a successful proof did not commit and resume the account");
	}
	const auto moved = mtp.dcOptions().customServer();
	if (AccountLifecycleRegressionAccess::endpointVerificationPending(*account)
		|| !mtp.isServerEnrollmentNetworkAllowed() || moved.ip != "127.0.0.1"
		|| moved.ipv6 || moved.port != int(discovery.port())
		|| !MTP::SameCustomServerEndpointRefreshIdentity(original, moved)) {
		return fail("the committed endpoint changed the pin identity");
	}
	auto failures = 0;
	auto sender = MTP::Sender(&mtp);
	const auto requestId = sender.request(MTPupdates_GetState())
							   .fail([&](const MTP::Error &) { ++failures; })
							   .send();
	const auto resumed = sender.pending(requestId);
	QCoreApplication::processEvents();
	const auto remainsPending = sender.pending(requestId);
	if (remainsPending) {
		mtp.cancel(requestId);
	}
	const auto completed
		= resumed && remainsPending && !failures
		  && WaitForRegressionCondition([&] { return callbackCount == 1; })
		  && !failureCount && !mtp.hasCallback(acceptedRequestId);
	if (!completed) {
		return fail("the accepted request callback did not complete");
	}
	if (!AccountLifecycleRegressionAccess::discoverCurrentEndpoint(*account)
		|| !mtp.isServerEnrollmentNetworkAllowed()
		|| AccountLifecycleRegressionAccess::endpointVerificationPending(
			*account)
		|| AccountLifecycleRegressionAccess::endpointRefreshPending(*account)
		|| AccountLifecycleRegressionAccess::endpointRefreshRetryScheduled(
			*account)
		|| !MTP::SameCustomServerPin(moved, mtp.dcOptions().customServer())) {
		return fail(
			"an unchanged endpoint paused or changed the active account");
	}
	discovery.deferVerifierReply();
	if (!discovery.restoreOriginalPin(account, moved, original)) {
		return fail("could not restore the stale pin for the mismatch case");
	}
	mtp.restart();
	auto mismatchCallbackCount = 0;
	const auto mismatchRequestId = mtp.send(
		MTPhelp_GetConfig(),
		[&](const MTP::Response &) {
			++mismatchCallbackCount;
			return true;
		},
		[&](const MTP::Error &, const MTP::Response &) {
			++failureCount;
			return true;
		});
	if (!mtp.hasCallback(mismatchRequestId) || !requestRefresh()
		|| mtp.isServerEnrollmentNetworkAllowed()
		|| !mtp.hasCallback(mismatchRequestId) || mismatchCallbackCount != 0
		|| !pausedRequestIsRefused()) {
		return fail("the mismatched-dc proof case did not pause requests");
	}
	discovery.replyToPendingVerifierConfigWithWrongDc();
	if (!WaitForRegressionCondition([&] {
			return !AccountLifecycleRegressionAccess::
				endpointVerificationPending(*account);
		})
		|| mtp.isServerEnrollmentNetworkAllowed()
		|| !mtp.hasCallback(mismatchRequestId) || mismatchCallbackCount != 0
		|| !MTP::SameCustomServerPin(original, mtp.dcOptions().customServer())
		|| !storedKeyIsRetained() || !pausedRequestIsRefused()
		|| discovery.hasPendingVerifierConfig()
		|| !AccountLifecycleRegressionAccess::endpointRefreshIdentityFailure(
			*account)
		|| AccountLifecycleRegressionAccess::endpointRefreshRetryScheduled(
			*account)) {
		return fail("a config naming another dc resumed or retried requests");
	}
	return true;
}

[[nodiscard]] bool
MtpRequestCompletesAfterEndpointRefresh(not_null<Main::Account *> account,
										const MTP::AuthKeyPtr &storedAuthKey) {
	auto &mtp = account->mtp();
	if (!storedAuthKey || !mtp.isServerEnrollmentNetworkAllowed()) {
		return false;
	}
	const auto original = mtp.dcOptions().customServer();
	if (!original.key) {
		return false;
	}
	auto candidate = original;
	candidate.ip = "127.0.0.1";
	candidate.ipv6 = false;
	const auto proofKey = RegressionAuthKey(0x11);
	const auto authenticatedProof = storedAuthKey->equals(proofKey);
	if (!authenticatedProof) {
		return false;
	}

	auto callbackCount = 0;
	auto failureCount = 0;
	auto callbackRequestId = mtpRequestId(0);
	const auto requestId = mtp.send(
		MTPupdates_GetState(),
		[&](const MTP::Response &response) {
			++callbackCount;
			callbackRequestId = response.requestId;
			return true;
		},
		[&](const MTP::Error &, const MTP::Response &) {
			++failureCount;
			return true;
		});
	auto pinChanged = false;
	const auto restore = gsl::finally([&] {
		if (mtp.hasCallback(requestId)) {
			mtp.cancel(requestId);
		}
		if (pinChanged
			&& mtp.dcOptions().refreshCustomServerEndpoint(candidate,
														   original)) {
			static_cast<void>(account->local().writeMtpConfig(true));
		}
		if (!mtp.isServerEnrollmentNetworkAllowed()) {
			mtp.resume();
		}
	});
	if (!mtp.hasCallback(requestId)) {
		return false;
	}

	mtp.pauseForServerEndpointRefresh();
	if (mtp.isServerEnrollmentNetworkAllowed() || !mtp.hasCallback(requestId)
		|| callbackCount != 0) {
		return false;
	}

	auto configPersisted = false;
	auto requestsResumed = false;
	const auto committed = MTP::CommitServerEndpointRefresh(
		original, candidate, authenticatedProof,
		[&] {
			pinChanged = mtp.dcOptions().refreshCustomServerEndpoint(original,
																	 candidate);
			return pinChanged;
		},
		[&] {
			configPersisted = account->local().writeMtpConfig(true);
			return configPersisted;
		},
		[&] {
			mtp.resume();
			requestsResumed = mtp.isServerEnrollmentNetworkAllowed();
		},
		[&] {
			static_cast<void>(mtp.dcOptions().refreshCustomServerEndpoint(
				candidate, original));
		});
	if (!committed || !configPersisted || !requestsResumed
		|| !mtp.hasCallback(requestId) || callbackCount != 0) {
		return false;
	}

	mtp.processCallback(MTP::Response{
		.reply = mtpBuffer{1},
		.requestId = requestId,
	});
	return callbackCount == 1 && failureCount == 0
		   && callbackRequestId == requestId && !mtp.hasCallback(requestId);
}

[[nodiscard]] bool IncompleteStoredSessionStartsPaused(Main::Domain &domain) {
	auto account = std::make_unique<Main::Account>(
		&domain, u"main-2327-incomplete-session-regression"_q, 0);
	auto config = account->prepareToStart(RegressionAuthKey(0x45));
	if (!config) {
		config = std::make_unique<MTP::Config>(MTP::Environment::Production);
	}
	account->setSessionUserId(UserId(4242));
	account->setSessionFromStorage(std::make_unique<Main::SessionSettings>(),
								   QByteArray(), 0);
	account->setLegacyMtpKey(RegressionAuthKey(0x44));

	if (!config->dcOptions().setCustomServer(MTP::CustomServer{
			.dcId = 2,
			.ip = "127.0.0.1",
			.port = 8443,
			.key = RegressionServerKey(),
		})) {
		return false;
	}
	account->start(std::move(config));
	if (account->sessionExists()
		|| account->willHaveSessionUniqueId(nullptr) != 0
		|| !account->mtp().getKeysForWrite().empty()
		|| !account->mtp().dcOptions().hasCustomServer()
		|| account->mtp().dcOptions().blocked()
		|| account->mtp().dcOptions().isAuthorized(2)
		|| account->mtp().isServerEnrollmentNetworkAllowed()) {
		return false;
	}

	auto pausedFailures = 0;
	auto sender = MTP::Sender(&account->mtp());
	const auto requestId
		= sender.request(MTPupdates_GetState())
			  .fail([&](const MTP::Error &error) {
				  if (MTP::IsServerEnrollmentPausedError(error)) {
					  ++pausedFailures;
				  }
			  })
			  .send();
	if (!sender.pending(requestId)) {
		return false;
	}
	QCoreApplication::processEvents();
	return !sender.pending(requestId) && pausedFailures == 1
		   && !account->mtp().isServerEnrollmentNetworkAllowed();
}

[[nodiscard]] bool HasAuthKey(not_null<Main::Account *> account,
							  MTP::AuthKey::KeyId keyId) {
	const auto keys = account->mtp().getKeysForWrite();
	return std::any_of(keys.begin(), keys.end(),
					   [=](const auto &key) { return key->keyId() == keyId; });
}

[[nodiscard]] bool HasNoAuthorizationState(not_null<Main::Account *> account) {
	return account->mtp().getKeysForWrite().empty() && !account->sessionExists()
		   && (account->willHaveSessionUniqueId(nullptr) == 0);
}

constexpr auto kSyntheticStockCacheBindingForRegression
	= Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = 0,
		.userIdKnown = true,
		.userId = 1,
};

[[nodiscard]] bool
PrepareSyntheticStockAccountForRegression(not_null<Main::Account *> account) {
	account->mtp().stopForServerEnrollment();
	account->mtp().dcOptions().constructUnenrolled();
	return account->local().writeMtpAuthorization()
		   && !account->mtp().dcOptions().blocked()
		   && account->mtp().dcOptions().unenrolled()
		   && account->mtp().dcOptions().configEnumDcIds().empty()
		   && !account->local().mtpAuthorizationWriteFailed()
		   && !account->local().hasStoredCustomServer()
		   && !account->local().customServerPinUnknown()
		   && HasNoAuthorizationState(account)
		   && (account->local().checkServerCacheBinding(
				   kSyntheticStockCacheBindingForRegression.fingerprint,
				   kSyntheticStockCacheBindingForRegression.userId)
			   == Storage::ServerCacheBindingStatus::Match);
}

[[nodiscard]] bool
RestartDomain(Main::Domain &domain,
			  LifecycleWriteCountsForRegressionTest *teardownWriteCounts
			  = nullptr,
			  bool pauseWritesOnStart = false, bool *writesPaused = nullptr,
			  const QByteArray &passcode = QByteArray()) {
	auto &app = Core::App();
	const auto applicationWindows = [&] {
		auto result = std::vector<Window::Controller *>();
		for (const auto widget : QApplication::topLevelWidgets()) {
			if (const auto window = app.findWindow(widget)) {
				if (std::find(result.begin(), result.end(), window)
					== result.end()) {
					result.push_back(window);
				}
			}
		}
		return result;
	};
	const auto windows = applicationWindows();
	for (const auto window : windows) {
		app.closeWindow(window);
	}
	if (!applicationWindows().empty()) {
		return false;
	}
	domain.local().writeAccounts();
	domain.finish();
	if (teardownWriteCounts) {
		*teardownWriteCounts = GetLifecycleWriteCountsForRegressionTest();
	}
	Storage::details::Sync();
	if (pauseWritesOnStart) {
		Storage::details::PauseWriteSchedulingForTest();
		if (writesPaused) {
			*writesPaused = true;
		}
	}
	if (domain.start(passcode) != Storage::StartResult::Success
		|| domain.accounts().empty()) {
		return false;
	}
	app.createPrimaryWindowForLifecycleRegression();
	const auto primary = app.activePrimaryWindow();
	if (!primary) {
		return false;
	}
	const auto active = &domain.active();
	if (primary->id().account != active) {
		primary->showAccount(active);
	}
	return &primary->account() == active;
}

[[nodiscard]] bool TeagramIconChoicePersistsAcrossSettingsReload() {
	auto settings = Core::Settings();
	if (Core::ReadTeagramIconChoice(settings)
		!= Core::TeagramIconChoice::MugSignal) {
		return false;
	}
	auto legacy = Core::Settings();
	legacy.writePref<bool>(Core::kLegacyTeagramIconChoicePreference, true);
	auto legacyReloaded = Core::Settings();
	legacyReloaded.addFromSerialized(legacy.serialize());
	if (Core::ReadTeagramIconChoice(legacyReloaded)
		!= Core::TeagramIconChoice::TPrimary) {
		return false;
	}
	for (const auto choice : {
			 Core::TeagramIconChoice::TPrimary,
			 Core::TeagramIconChoice::MugSignal,
			 Core::TeagramIconChoice::MugGreen,
			 Core::TeagramIconChoice::MugCrimson,
			 Core::TeagramIconChoice::TCrimson,
			 Core::TeagramIconChoice::MugBrown,
			 Core::TeagramIconChoice::TBrown,
		 }) {
		Core::WriteTeagramIconChoice(settings, choice);
		auto reloaded = Core::Settings();
		reloaded.addFromSerialized(settings.serialize());
		if (Core::ReadTeagramIconChoice(reloaded) != choice) {
			return false;
		}
	}
	std::fprintf(stderr,
				 "Teagram icon choice persistence regression passed.\n");
	return true;
}

[[nodiscard]] MTPUser RegressionUser(UserId id, bool self, const QString &phone,
									 bool premium = false);

[[nodiscard]] bool CacheMismatchWaitsForDestructiveConfirmation(
	not_null<Main::Account *> account,
	std::shared_ptr<MTP::details::RSAPublicKey> candidateKey,
	UserId candidateUserId, uint64 retainedFingerprint, uint64 retainedUserId) {
	if (!ConfigurePinnedServer(account, candidateKey)) {
		return false;
	}
	account->setSessionUserId(candidateUserId);
	if (account->createSession(RegressionUser(candidateUserId, true, QString()),
							   std::make_unique<Main::SessionSettings>())) {
		return false;
	}
	const auto candidateFingerprint = candidateKey->fingerprint();
	if (account->sessionExists()
		|| !account->serverCacheBindingMismatchPending()
		|| account->mtp().isServerEnrollmentNetworkAllowed()
		|| account->local().checkServerCacheBinding(retainedFingerprint,
													retainedUserId)
			   != Storage::ServerCacheBindingStatus::Match
		|| account->local().checkServerCacheBinding(candidateFingerprint,
													candidateUserId.bare)
			   != Storage::ServerCacheBindingStatus::Mismatch) {
		return false;
	}
	if (account->beginServerReenrollment(
			Main::details::ServerReenrollmentPrompt::IdentityChange, true)
		|| account->beginServerReenrollment(
			Main::details::ServerReenrollmentPrompt::DestructiveConfirmation,
			false)
		|| account->local().serverReenrollmentPending()) {
		return false;
	}
	return account->local().checkServerCacheBinding(retainedFingerprint,
													retainedUserId)
		   == Storage::ServerCacheBindingStatus::Match;
}

template <typename Result, typename Start>
[[nodiscard]] std::optional<Result> AwaitCacheCallback(Start start,
													   int timeoutMs = 5000) {
	struct State {
		std::optional<Result> result;
		QEventLoop *loop = nullptr;
		bool active = true;
		bool completed = false;
	};
	const auto state = std::make_shared<State>();
	auto loop = QEventLoop();
	const auto application = QCoreApplication::instance();
	if (!application) {
		return std::nullopt;
	}
	state->loop = &loop;
	QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
	// The callback only posts owned state; the queued handler touches the loop
	// while it is active on this thread.
	start([state, application](Result result) mutable {
		QMetaObject::invokeMethod(
			application,
			[state, result = std::move(result)]() mutable {
				if (!state->active || state->completed || !state->loop) {
					return;
				}
				state->result.emplace(std::move(result));
				state->completed = true;
				state->loop->quit();
			},
			Qt::QueuedConnection);
	});
	loop.exec();
	state->active = false;
	state->loop = nullptr;
	return std::move(state->result);
}

[[nodiscard]] bool CacheCallbackTimeoutIsSafe() {
	const auto failure = AwaitCacheCallback<int>([](auto done) { done(-1); });
	if (!failure || (*failure != -1)) {
		return false;
	}
	auto release = std::promise<void>();
	const auto waitForRelease = release.get_future().share();
	auto delayed = std::thread();
	const auto timedOut = AwaitCacheCallback<int>(
		[&](auto done) {
			delayed = std::thread(
				[done = std::move(done), waitForRelease]() mutable {
					waitForRelease.wait();
					done(1);
				});
		},
		1);
	release.set_value();
	delayed.join();
	QCoreApplication::processEvents();
	return !timedOut;
}

[[nodiscard]] bool
CacheOperationSucceeded(const std::optional<Storage::Cache::Error> &result) {
	return result && (result->type == Storage::Cache::Error::Type::None);
}

#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
[[nodiscard]] bool WaitForCacheCleaner(Storage::Cache::Database &cache) {
	cache.sync();
	const auto finished = AwaitCacheCallback<bool>([&](auto done) {
		cache.waitForCleaner(
			[done = std::move(done)]() mutable { done(true); });
	});
	if (!finished || !*finished) {
		return false;
	}
	cache.sync();
	return true;
}
#endif

[[nodiscard]] bool OpenCache(Storage::Cache::Database &cache,
							 not_null<Main::Account *> account,
							 bool mediaCache = false) {
	return CacheOperationSucceeded(
		AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
			cache.open(mediaCache ? account->local().cacheBigFileKey()
								  : account->local().cacheKey(),
					   std::move(done));
		}));
}

class RegressionAccountCleanup final {
  public:
	RegressionAccountCleanup(Main::Domain &domain,
							 not_null<Main::Account *> account,
							 not_null<Main::Account *> fallback,
							 bool retainSession = false)
		: _domain(domain), _account(base::make_weak(account.get())),
		  _fallback(base::make_weak(fallback.get())),
		  _retainSession(retainSession) {
		_domain.activate(account);
	}

	RegressionAccountCleanup(const RegressionAccountCleanup &) = delete;
	RegressionAccountCleanup &operator=(const RegressionAccountCleanup &)
		= delete;

	~RegressionAccountCleanup() { (void)cleanup(); }

	[[nodiscard]] bool retainedSession() const {
		const auto account = _account.get();
		return account && account->sessionExists();
	}

	[[nodiscard]] bool fallbackActive() const {
		const auto fallback = _fallback.get();
		return fallback && (&_domain.active() == fallback);
	}

	[[nodiscard]] bool cleanup() {
		if (_cleaned) {
			return (_released || _retainSession) && _cacheCleanupPassed
				   && (!_retainSession
					   || (retainedSession() && fallbackActive()));
		}
		_cleaned = true;
		const auto account = _account.get();
		if (!account) {
			_released = true;
			return true;
		}
		const auto guarded = not_null<Main::Account *>(account);
		const auto hadSession = account->sessionExists();
		auto cache
			= hadSession ? account->session().data().cacheIfAllowed() : nullptr;
		auto mediaCache
			= hadSession ? account->session().data().cacheBigFileIfAllowed()
						 : nullptr;
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
		if (hadSession) {
			const auto cacheFinished = !cache || WaitForCacheCleaner(*cache);
			const auto mediaCacheFinished
				= !mediaCache || WaitForCacheCleaner(*mediaCache);
			_cacheCleanupPassed = cacheFinished && mediaCacheFinished;
		}
#endif
		if (const auto window = Core::App().separateWindowFor(guarded)) {
			Core::App().closeWindow(window);
		}
#if !defined(Q_OS_MAC) || !defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
		if (cache) {
			cache->sync();
		}
		if (mediaCache) {
			mediaCache->sync();
		}
		if (!_retainSession) {
			if (const auto current = _account.get();
				current && current->sessionExists()) {
				current->forcedLogOut();
			}
		}
#endif
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
		if (!_retainSession) {
			if (const auto current = _account.get();
				current && current->sessionExists()) {
				current->forcedLogOut();
			}
		}
#endif
		if (const auto fallback = _fallback.get();
			fallback && (&_domain.active() != fallback)) {
			_domain.activate(not_null<Main::Account *>(fallback));
		}
		QCoreApplication::processEvents();
		_domain.removeRedundantAccounts();
		QCoreApplication::processEvents();
		_domain.removeRedundantAccounts();
		// Events queued while restoring the fallback can activate another
		// account. Make the fallback the final active account after draining
		// those events, while keeping the synthetic session alive for shutdown.
		if (_retainSession) {
			const auto fallback = _fallback.get();
			if (fallback && (&_domain.active() != fallback)) {
				_domain.activate(not_null<Main::Account *>(fallback));
			}
		}
		_released = _account.empty();
		_cleaned = _released || _retainSession;
		return _cleaned && _cacheCleanupPassed
			   && (!_retainSession || (retainedSession() && fallbackActive()));
	}

  private:
	Main::Domain &_domain;
	base::weak_ptr<Main::Account> _account;
	base::weak_ptr<Main::Account> _fallback;
	const bool _retainSession = false;
	bool _cleaned = false;
	bool _released = false;
	bool _cacheCleanupPassed = true;
};

[[nodiscard]] bool WriteCachePayload(not_null<Main::Account *> account,
									 const Storage::Cache::Key &key,
									 const QByteArray &payload) {
	auto cache = Core::App().databases().get(account->local().cachePath(),
											 account->local().cacheSettings());
	if (!OpenCache(*cache, account)) {
		return false;
	}
	return CacheOperationSucceeded(
		AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
			cache->put(key, QByteArray(payload), std::move(done));
		}));
}

[[nodiscard]] bool CachePayloadMatches(Storage::Cache::Database &cache,
									   const Storage::Cache::Key &key,
									   const QByteArray &expected) {
	const auto payload = AwaitCacheCallback<QByteArray>(
		[&](auto done) { cache.get(key, std::move(done)); });
	return payload && (*payload == expected);
}

[[nodiscard]] bool
PersistedCachePayloadMatches(not_null<Main::Account *> account,
							 const Storage::Cache::Key &key,
							 const QByteArray &expected) {
	auto cache = Core::App().databases().get(account->local().cachePath(),
											 account->local().cacheSettings());
	return OpenCache(*cache, account)
		   && CachePayloadMatches(*cache, key, expected);
}

#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
using CacheGetter = Fn<Storage::Cache::Database &()>;
using CacheClearer = Fn<void()>;
using CachePointerGetter = Fn<Storage::Cache::Database *()>;
using RefusedCacheReaderRegression = Fn<bool()>;

class RefusedCacheLoader final : public Media::Streaming::Loader {
  public:
	static constexpr auto kSize = int64(81) * Loader::kPartSize;

	Storage::Cache::Key baseCacheKey() const override {
		return {0x5245465553454443ULL, 0x4143484554455354ULL};
	}

	int64 size() const override { return kSize; }

	void load(int64 offset) override {
		QMutexLocker lock(&_mutex);
		_loaded.emplace(offset);
	}

	void cancel(int64) override {}

	void resetPriorities() override {}

	void setPriority(int) override {}

	void stop() override {}

	void tryRemoveFromQueue() override {}

	rpl::producer<Media::Streaming::LoadedPart> parts() const override {
		return _parts.events();
	}

	rpl::producer<Media::Streaming::SpeedEstimate>
	speedEstimate() const override {
		return _speed.events();
	}

	void
	attachDownloader(not_null<Storage::StreamedFileDownloader *>) override {}

	void clearAttachedDownloader() override {}

	[[nodiscard]] bool loaded(int64 offset) const {
		QMutexLocker lock(&_mutex);
		return _loaded.contains(offset);
	}

  private:
	mutable QMutex _mutex;
	std::set<int64> _loaded;
	rpl::event_stream<Media::Streaming::LoadedPart> _parts;
	rpl::event_stream<Media::Streaming::SpeedEstimate> _speed;
};

[[nodiscard]] bool
RunRefusedCacheStreamingRegression(CachePointerGetter cache) {
	auto loader = std::make_unique<RefusedCacheLoader>();
	auto rawLoader = loader.get();
	auto reader = std::make_shared<Media::Streaming::Reader>(std::move(loader),
															 std::move(cache));
	auto notify = std::make_shared<crl::semaphore>();
	struct Result {
		std::atomic<bool> completed = false;
		std::atomic<bool> cancelled = false;
		Media::Streaming::Reader::FillState state
			= Media::Streaming::Reader::FillState::WaitingCache;
	};
	const auto result = std::make_shared<Result>();
	auto entered = QSemaphore();
	auto loop = QEventLoop();
	auto timeout = QTimer();
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	auto streaming = std::thread([=, &entered, &loop] {
		auto buffer = QByteArray(1, Qt::Uninitialized);
		auto state
			= reader->fill(0, bytes::make_detached_span(buffer), notify.get());
		entered.release();
		while ((state != Media::Streaming::Reader::FillState::Failed)
			   && !rawLoader->loaded(0)
			   && !result->cancelled.load(std::memory_order_acquire)) {
			notify->acquire();
			if (result->cancelled.load(std::memory_order_acquire)) {
				break;
			}
			state = reader->fill(0, bytes::make_detached_span(buffer),
								 notify.get());
		}
		result->state = state;
		result->completed.store(true, std::memory_order_release);
		QMetaObject::invokeMethod(
			&loop, [&loop] { loop.quit(); }, Qt::QueuedConnection);
	});
	entered.acquire();
	if (!result->completed.load(std::memory_order_acquire)) {
		timeout.start(5000);
		loop.exec();
	}
	const auto completed = result->completed.load(std::memory_order_acquire);
	if (!completed) {
		result->cancelled.store(true, std::memory_order_release);
		notify->release();
	}
	streaming.join();
	reader->stopStreaming();
	return completed
		   && (result->state
			   == Media::Streaming::Reader::FillState::WaitingRemote)
		   && rawLoader->loaded(0);
}

[[nodiscard]] bool
RunRefusedCacheDownloaderRegression(not_null<Main::Account *> account,
									CachePointerGetter cache) {
	auto loader = std::make_unique<RefusedCacheLoader>();
	auto rawLoader = loader.get();
	auto reader = std::make_shared<Media::Streaming::Reader>(std::move(loader),
															 std::move(cache));
	auto downloader = std::make_unique<Storage::StreamedFileDownloader>(
		not_null<Main::Session *>(&account->session()), 1, 2,
		Data::FileOrigin(), Storage::Cache::Key{1, 2}, MediaKey{0, 0}, reader,
		Core::MacProtectedPath::ProfileRoot()
			+ u"tdata/refused_cache_download"_q,
		RefusedCacheLoader::kSize, DocumentFileLocation, LoadToFileOnly,
		LoadFromCloudOrLocal, false, 0);
	auto loop = QEventLoop();
	auto timeout = QTimer();
	auto poll = QTimer();
	timeout.setSingleShot(true);
	poll.setInterval(10);
	QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
		if (rawLoader->loaded(0)) {
			loop.quit();
		}
	});
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	reader->loadForDownloader(downloader.get(), 0);
	reader->continueDownloaderFromMainThread();
	if (!rawLoader->loaded(0)) {
		poll.start();
		timeout.start(5000);
		loop.exec();
	}
	poll.stop();
	return rawLoader->loaded(0);
}

[[nodiscard]] bool
RunRefusedCacheReaderRegressions(not_null<Main::Account *> account,
								 bool mediaCache) {
	const auto cache = [=] {
		auto &data = account->session().data();
		return mediaCache ? data.cacheBigFileIfAllowed()
						  : data.cacheIfAllowed();
	};
	const auto streaming = RunRefusedCacheStreamingRegression(cache);
	const auto downloading
		= RunRefusedCacheDownloaderRegression(account, cache);
	return streaming && downloading;
}
#endif

[[nodiscard]] bool RunCacheConcurrentDeletionRegression() {
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		return true;
	}
	const auto parent
		= QDir(Core::MacProtectedPath::ProfileRoot()).filePath("tdata");
	if (!QDir().mkpath(parent)) {
		return false;
	}
	auto directory
		= QTemporaryDir(QDir(parent).filePath("cache-scan-deletion-XXXXXX"));
	const auto vanished = QDir(directory.path()).filePath("vanished");
	if (!directory.isValid()
		|| !WriteFixtureFile(vanished, "synthetic cache entry")) {
		return false;
	}
	auto deleted = false;
	const auto allowed = Core::MacProtectedPath::CheckCachePathForTesting(
		directory.path(), "Tests::ProtectedCache::concurrent-deletion",
		[&](const QString &entry) {
			if (entry != vanished) {
				return;
			}
			auto remove = std::thread([&] { deleted = QFile::remove(entry); });
			remove.join();
		});
	return allowed && deleted && !QFileInfo::exists(vanished);
#else
	return true;
#endif
}

#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
[[nodiscard]] QString ActiveCacheVersionPath(const QString &path) {
	auto versionFile = QFile(QDir(path).filePath("version"));
	auto version = qint32(0);
	if (versionFile.open(QIODevice::ReadOnly)) {
		const auto read = versionFile.read(reinterpret_cast<char *>(&version),
										   qint64(sizeof(version)));
		if (read < 0) {
			return {};
		} else if (read == qint64(sizeof(version)) && version < 0) {
			return {};
		} else if (read != qint64(sizeof(version))) {
			version = 0;
		}
	} else if (QFileInfo::exists(versionFile.fileName())) {
		return {};
	}
	const auto active = QDir(path).filePath(QString::number(version));
	return QFileInfo(active + "/binlog").isFile() ? active : QString();
}

[[nodiscard]] bool
RunPostOpenCacheSymlinkRegression(const QString &path, const QString &fixture,
								  CacheGetter cache, CacheClearer clearCaches,
								  RefusedCacheReaderRegression cacheRefusal) {
	const auto seedKey = Storage::Cache::Key{
		0x4d41494e39353731ULL,
		0x4341434845534545ULL,
	};
	const auto writeKey = Storage::Cache::Key{
		0x4d41494e39353732ULL,
		0x4341434845575249ULL,
	};
	const auto payload = QByteArray("post-open cache guard seed");
	const auto seed = AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
		cache().put(seedKey, QByteArray(payload), std::move(done));
	});
	if (!CacheOperationSucceeded(seed)) {
		std::fprintf(stderr,
					 "Post-open cache setup failed: seed error=%d path=%s.\n",
					 seed ? int(seed->type) : -1, qPrintable(path));
		return false;
	}
	cache().sync();

	const auto active = ActiveCacheVersionPath(path);
	const auto saved = active + ".guard-test-original";
	if (active.isEmpty() || QFileInfo::exists(saved)
		|| !QDir().rename(active, saved)) {
		return false;
	}
	auto restored = false;
	const auto restore = gsl::finally([&] {
		if (!restored) {
			QFile::remove(active);
			QDir().rename(saved, active);
		}
	});
	if (!QFile::link(fixture, active)) {
		return false;
	}
	const auto readerRefused = cacheRefusal();
	const auto read = AwaitCacheCallback<QByteArray>(
		[&](auto done) { cache().get(seedKey, std::move(done)); });
	const auto readRefused = read && read->isEmpty();
	const auto write = AwaitCacheCallback<Storage::Cache::Error>(
		[&](auto done) {
			cache().put(writeKey, QByteArray("must not reach protected cache"),
						std::move(done));
		});
	clearCaches();
	cache().sync();
	const auto writeRefused
		= write && (write->type != Storage::Cache::Error::Type::None);
	const auto aliasRemoved = QFile::remove(active);
	const auto originalRestored = QDir().rename(saved, active);
	restored = aliasRemoved && originalRestored;
	cache().sync();
	const auto passed
		= readerRefused && readRefused && writeRefused && restored;
	if (!passed) {
		std::fprintf(
			stderr,
			"Post-open cache regression failed: reader=%d read=%d write=%d "
			"restored=%d path=%s.\n",
			readerRefused, readRefused, writeRefused, restored,
			qPrintable(path));
	}
	return passed;
}

[[nodiscard]] bool RunClearThenCacheSymlinkRegression(
	not_null<Main::Account *> account, bool mediaCache, const QString &path,
	const QString &fixture, const QString &otherFixture,
	RefusedCacheReaderRegression otherCacheRefusal) {
	auto &data = account->session().data();
	const auto cache = [&]() -> Storage::Cache::Database & {
		return mediaCache ? data.cacheBigFile() : data.cache();
	};
	const auto otherCache = [&]() -> Storage::Cache::Database & {
		return mediaCache ? data.cache() : data.cacheBigFile();
	};
	const auto cacheIfAllowed = [&] {
		return mediaCache ? data.cacheBigFileIfAllowed()
						  : data.cacheIfAllowed();
	};
	const auto otherCachePath = mediaCache
									? account->local().cachePath()
									: account->local().cacheBigFilePath();
	const auto beforeClear = ActiveCacheVersionPath(path);
	if (beforeClear.isEmpty()) {
		return false;
	}
	auto paused = false;
	auto blockedDuringClear = false;
	auto cacheAllowedPreserved = false;
	const auto writeKey = Storage::Cache::Key{
		0x434c454152474150ULL,
		0x4341434845575249ULL,
	};
	const auto writePayload = QByteArray("cache clear rotation window");
	auto blockedWrite = std::optional<Storage::Cache::Error>();
	auto clearCallbackOnMain = std::atomic_bool(false);
	data.setCacheClearPauseForTesting(mediaCache, [&] {
		paused = true;
		blockedDuringClear = cacheIfAllowed() == nullptr;
		cacheAllowedPreserved = data.cacheAllowedForTesting(mediaCache);
		blockedWrite
			= AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
				  cache().put(writeKey, QByteArray(writePayload),
							  std::move(done));
			  });
	});
	const auto cleared = AwaitCacheCallback<Storage::Cache::Error>(
		[&](auto done) {
			data.clearCacheDatabase(
				mediaCache, false,
				[&,
				 done = std::move(done)](Storage::Cache::Error error) mutable {
					clearCallbackOnMain.store(
						QThread::currentThread()
							== QCoreApplication::instance()->thread(),
						std::memory_order_release);
					done(std::move(error));
				});
		},
		10000);
	const auto clearCompleted = cleared.has_value();
	const auto callbackOnMain
		= clearCallbackOnMain.load(std::memory_order_acquire);
	const auto blockedWriteRefused
		= blockedWrite
		  && (blockedWrite->type != Storage::Cache::Error::Type::None);
	cache().sync();
	const auto afterClear = ActiveCacheVersionPath(path);
	const auto rotated = !afterClear.isEmpty() && (afterClear != beforeClear);
	const auto allowedAfterClear = cacheIfAllowed() != nullptr;
	const auto write
		= AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
			  cache().put(writeKey, QByteArray(writePayload), std::move(done));
		  });
	const auto wroteAfterClear
		= write && (write->type == Storage::Cache::Error::Type::None)
		  && CachePayloadMatches(cache(), writeKey, writePayload);
	const auto rootSwapTarget = fixture;
	const auto rootSwapSaved = path + ".clear-root-swap-original";
	const auto rootSwapTargetConfigured
		= !rootSwapTarget.isEmpty() && !QFileInfo::exists(rootSwapSaved);
	auto rootMoved = false;
	auto rootLinked = false;
	if (rootSwapTargetConfigured) {
		data.setCacheClearPauseForTesting(mediaCache, [&] {
			rootMoved = QDir().rename(path, rootSwapSaved);
			rootLinked = rootMoved && QFile::link(rootSwapTarget, path);
		});
	}
	const auto rootSwapClear
		= rootSwapTargetConfigured
			  ? AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
					data.clearCacheDatabase(mediaCache, false, std::move(done));
				})
			  : std::optional<Storage::Cache::Error>();
	const auto rootSwapRefused
		= rootSwapClear
		  && (rootSwapClear->type != Storage::Cache::Error::Type::None);
	const auto rootLinkRemoved = !rootLinked || QFile::remove(path);
	const auto rootRestored
		= rootMoved && rootLinkRemoved && QDir().rename(rootSwapSaved, path);
	const auto otherCleared = AwaitCacheCallback<Storage::Cache::Error>(
		[&](auto done) {
			data.clearCacheDatabase(!mediaCache, false, std::move(done));
		},
		10000);
	otherCache().sync();
	const auto otherClearSucceeded
		= otherCleared && CacheOperationSucceeded(otherCleared);
	const auto swapped = rotated && allowedAfterClear && otherClearSucceeded
						 && RunPostOpenCacheSymlinkRegression(
							 otherCachePath, otherFixture, otherCache, [] {},
							 otherCacheRefusal);
	const auto passed = paused && blockedDuringClear && cacheAllowedPreserved
						&& blockedWriteRefused && clearCompleted
						&& callbackOnMain && CacheOperationSucceeded(cleared)
						&& rotated && allowedAfterClear && wroteAfterClear
						&& swapped && rootSwapTargetConfigured && rootMoved
						&& rootLinked && rootSwapRefused && rootRestored;
	if (!passed) {
		std::fprintf(
			stderr,
			"Clear-then-swap cache regression failed: paused=%d "
			"blocked_during=%d "
			"allowed_preserved=%d "
			"blocked_write_refused=%d clear_completed=%d callback_on_main=%d "
			"rotated=%d "
			"allowed_after=%d "
			"write_after_clear=%d other_clear=%d swapped=%d "
			"root_swap_target_configured=%d "
			"root_moved=%d root_linked=%d "
			"root_swap_refused=%d "
			"root_restored=%d path=%s.\n",
			paused, blockedDuringClear, cacheAllowedPreserved,
			blockedWriteRefused, clearCompleted, callbackOnMain, rotated,
			allowedAfterClear, wroteAfterClear, otherClearSucceeded, swapped,
			rootSwapTargetConfigured, rootMoved, rootLinked, rootSwapRefused,
			rootRestored, qPrintable(path));
	}
	return passed;
}

[[nodiscard]] bool
RunCacheVersionMarkerRewriteRegression(Main::Domain &domain, UserId selfId,
									   not_null<Main::Account *> fallback,
									   bool mediaCache) {
	const auto guarded = domain.add(MTP::Environment::Production);
	auto accountCleanup = RegressionAccountCleanup(domain, guarded, fallback);
	guarded->mtp().stopForServerEnrollment();
	guarded->setSessionUserId(selfId);
	const auto path = mediaCache ? guarded->local().cacheBigFilePath()
								 : guarded->local().cachePath();
	if (!guarded->createSession(RegressionUser(selfId, true, QString()),
								std::make_unique<Main::SessionSettings>())) {
		return false;
	}
	auto &data = guarded->session().data();
	const auto cacheIfAllowed = [&] {
		return mediaCache ? data.cacheBigFileIfAllowed()
						  : data.cacheIfAllowed();
	};
	if (!WaitForRegressionCondition([&] {
			return data.cacheInitializationFinishedForTesting(mediaCache)
				   && (cacheIfAllowed() != nullptr);
		})) {
		return false;
	}
	const auto cleared = AwaitCacheCallback<Storage::Cache::Error>(
		[&](auto done) {
			data.clearCacheDatabase(mediaCache, false, std::move(done));
		},
		10000);
	const auto database = cacheIfAllowed();
	if (!CacheOperationSucceeded(cleared) || !database) {
		return false;
	}
	database->sync();
	const auto active = ActiveCacheVersionPath(path);
	const auto markerPath = QDir(path).filePath("version");
	auto marker = QFile(markerPath);
	if (active.isEmpty() || !marker.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto originalMarker = marker.readAll();
	marker.close();
	if (originalMarker.size() != qint64(sizeof(qint32))) {
		return false;
	}
	const auto rewrittenVersion
		= qint32(QFileInfo(active).fileName().toInt() + 1);
	const auto rewrittenMarker
		= QByteArray(reinterpret_cast<const char *>(&rewrittenVersion),
					 int(sizeof(rewrittenVersion)));
	if (rewrittenMarker == originalMarker) {
		return false;
	}
	auto markerRewriteSucceeded = false;
	data.setCacheClearPauseForTesting(mediaCache, [&] {
		auto rewritten = QFile(markerPath);
		markerRewriteSucceeded
			= rewritten.open(QIODevice::WriteOnly | QIODevice::Truncate)
			  && (rewritten.write(rewrittenMarker) == rewrittenMarker.size())
			  && rewritten.flush();
	});
	const auto rejected = AwaitCacheCallback<Storage::Cache::Error>(
		[&](auto done) {
			data.clearCacheDatabase(mediaCache, false, std::move(done));
		},
		10000);
	auto unchanged = QFile(markerPath);
	const auto markerBytesUnchanged
		= unchanged.open(QIODevice::ReadOnly)
		  && (unchanged.readAll() == rewrittenMarker);
	const auto clearRefused
		= rejected && (rejected->type == Storage::Cache::Error::Type::IO);
	const auto cacheRefused = cacheIfAllowed() == nullptr;
	const auto passed = markerRewriteSucceeded && clearRefused && cacheRefused
						&& markerBytesUnchanged;
	if (!passed) {
		std::fprintf(
			stderr,
			"Cache version marker rewrite regression failed: rewrite=%d "
			"clear_refused=%d cache_refused=%d marker_unchanged=%d path=%s.\n",
			markerRewriteSucceeded, clearRefused, cacheRefused,
			markerBytesUnchanged, qPrintable(path));
	}
	return passed && accountCleanup.cleanup();
}

[[nodiscard]] bool RunPendingCacheClearSessionDestructionRegression(
	Main::Domain &domain, UserId selfId, bool mediaCache) {
	const auto fallback = not_null<Main::Account *>(&domain.active());
	const auto guarded = domain.add(MTP::Environment::Production);
	auto accountCleanup = RegressionAccountCleanup(domain, guarded, fallback);
	guarded->mtp().stopForServerEnrollment();
	guarded->setSessionUserId(selfId);
	const auto path = mediaCache ? guarded->local().cacheBigFilePath()
								 : guarded->local().cachePath();
	if (!guarded->createSession(RegressionUser(selfId, true, QString()),
								std::make_unique<Main::SessionSettings>())) {
		return false;
	}
	const auto guardedWeak = base::make_weak(guarded.get());
	auto cleanup = gsl::finally([guardedWeak] {
		if (const auto account = guardedWeak.get();
			account && account->sessionExists()) {
			account->forcedLogOut();
		}
	});
	auto &data = guarded->session().data();
	const auto cacheIfAllowed = [&] {
		return mediaCache ? data.cacheBigFileIfAllowed()
						  : data.cacheIfAllowed();
	};
	if (!WaitForRegressionCondition([&] {
			return data.cacheInitializationFinishedForTesting(mediaCache)
				   && (cacheIfAllowed() != nullptr);
		})) {
		return false;
	}
	struct State {
		QSemaphore mainUpdateQueued;
		bool completed = false;
		bool callbackOnMain = false;
		std::optional<Storage::Cache::Error> error;
	};
	const auto state = std::make_shared<State>();
	data.setCacheClearHandoffForTesting(
		mediaCache, [state] { state->mainUpdateQueued.release(); });
	data.clearCacheDatabase(
		mediaCache, false, [state](Storage::Cache::Error error) {
			state->callbackOnMain = QThread::currentThread()
									== QCoreApplication::instance()->thread();
			state->error = std::move(error);
			state->completed = true;
		});
	const auto mainUpdateQueued = state->mainUpdateQueued.tryAcquire(1, 10000);
	const auto accessStayedBlocked = mainUpdateQueued
									 && data.cacheAllowedForTesting(mediaCache)
									 && (cacheIfAllowed() == nullptr);
	guarded->forcedLogOut();
	const auto sessionDestroyed = !guarded->sessionExists();
	auto cacheDatabase = Core::App().databases().get(
		guarded->local().cachePath(), guarded->local().cacheSettings());
	auto mediaCacheDatabase
		= Core::App().databases().get(guarded->local().cacheBigFilePath(),
									  guarded->local().cacheBigFileSettings());
	const auto callbackCompleted
		= WaitForRegressionCondition([&] { return state->completed; });
	cacheDatabase->sync();
	mediaCacheDatabase->sync();
	const auto passed = mainUpdateQueued && accessStayedBlocked
						&& sessionDestroyed && callbackCompleted
						&& state->callbackOnMain
						&& CacheOperationSucceeded(state->error);
	if (!passed) {
		std::fprintf(stderr,
					 "Pending cache clear logout regression failed: media=%d "
					 "main_update_queued=%d blocked=%d destroyed=%d "
					 "callback_completed=%d callback_on_main=%d path=%s.\n",
					 mediaCache, mainUpdateQueued, accessStayedBlocked,
					 sessionDestroyed, callbackCompleted, state->callbackOnMain,
					 qPrintable(path));
	}
	return passed && accountCleanup.cleanup();
}

[[nodiscard]] bool
RunLogoutBeforeCacheInitializationRegression(Main::Domain &domain,
											 UserId selfId, bool mediaCache) {
	const auto fallback = not_null<Main::Account *>(&domain.active());
	const auto guarded = domain.add(MTP::Environment::Production);
	auto accountCleanup = RegressionAccountCleanup(domain, guarded, fallback);
	guarded->mtp().stopForServerEnrollment();
	guarded->setSessionUserId(selfId);
	const auto path = mediaCache ? guarded->local().cacheBigFilePath()
								 : guarded->local().cachePath();
	const auto settings = mediaCache ? guarded->local().cacheBigFileSettings()
									 : guarded->local().cacheSettings();
	const auto seedKey = Storage::Cache::Key{
		0x4c4f474f55544341ULL,
		mediaCache ? 0x4348454d45444941ULL : 0x4348454341434845ULL,
	};
	const auto payload = QByteArray("cache must be cleared on pending logout");
	struct QueueGate {
		QSemaphore entered;
		QSemaphore resume;
	};
	const auto gate = std::make_shared<QueueGate>();
	const auto releaseGate = gsl::finally([&] {
		gate->resume.release();
		auto drain = Core::App().databases().get(path, settings);
		drain->sync();
	});
	{
		auto cache = Core::App().databases().get(path, settings);
		auto key = mediaCache ? guarded->local().cacheBigFileKey()
							  : guarded->local().cacheKey();
		const auto opened = CacheOperationSucceeded(
			AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
				cache->open(std::move(key), std::move(done));
			}));
		const auto seeded
			= opened
			  && CacheOperationSucceeded(
				  AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
					  cache->put(seedKey, QByteArray(payload), std::move(done));
				  }));
		if (!seeded) {
			return false;
		}
		cache->get(seedKey, [gate](QByteArray &&) {
			gate->entered.release();
			gate->resume.acquire();
		});
		if (!gate->entered.tryAcquire(1, 10000)) {
			return false;
		}
	}
	const auto created
		= guarded->createSession(RegressionUser(selfId, true, QString()),
								 std::make_unique<Main::SessionSettings>());
	if (!created) {
		return false;
	}
	auto &data = guarded->session().data();
	const auto initializationPending
		= !data.cacheInitializationFinishedForTesting(mediaCache);
	guarded->forcedLogOut();
	const auto sessionDestroyed = !guarded->sessionExists();
	auto cacheDatabase = Core::App().databases().get(
		guarded->local().cachePath(), guarded->local().cacheSettings());
	auto mediaCacheDatabase
		= Core::App().databases().get(guarded->local().cacheBigFilePath(),
									  guarded->local().cacheBigFileSettings());
	auto &verification = mediaCache ? mediaCacheDatabase : cacheDatabase;
	auto &otherCacheDatabase = mediaCache ? cacheDatabase : mediaCacheDatabase;
	gate->resume.release();
	verification->sync();
	const auto reopened = CacheOperationSucceeded(
		AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
			auto key = mediaCache ? guarded->local().cacheBigFileKey()
								  : guarded->local().cacheKey();
			verification->open(std::move(key), std::move(done));
		}));
	const auto value = reopened
						   ? AwaitCacheCallback<QByteArray>([&](auto done) {
								 verification->get(seedKey, std::move(done));
							 })
						   : std::optional<QByteArray>();
	const auto cleared = value && value->isEmpty();
	const auto closed = AwaitCacheCallback<int>([&](auto done) {
		verification->close([done = std::move(done)]() mutable { done(1); });
	});
	verification->sync();
	otherCacheDatabase->close();
	otherCacheDatabase->sync();
	const auto passed = initializationPending && sessionDestroyed && cleared
						&& closed && (*closed == 1);
	if (!passed) {
		std::fprintf(
			stderr,
			"Logout before cache initialization regression failed: media=%d "
			"pending=%d destroyed=%d cleared=%d path=%s.\n",
			mediaCache, initializationPending, sessionDestroyed, cleared,
			qPrintable(path));
	}
	return passed && accountCleanup.cleanup();
}

[[nodiscard]] bool RunFailedCacheInitializationAccessRegression(
	Main::Domain &domain, UserId selfId, const ProtectedCacheFixtures &fixtures,
	bool mediaCache) {
	const auto fallback = not_null<Main::Account *>(&domain.active());
	const auto guarded = domain.add(MTP::Environment::Production);
	auto accountCleanup = RegressionAccountCleanup(domain, guarded, fallback);
	guarded->mtp().stopForServerEnrollment();
	guarded->setSessionUserId(selfId);
	const auto cachePath = mediaCache ? guarded->local().cacheBigFilePath()
									  : guarded->local().cachePath();
	const auto settings = mediaCache ? guarded->local().cacheBigFileSettings()
									 : guarded->local().cacheSettings();
	auto opened = Storage::Cache::Database(cachePath, settings);
	if (!OpenCache(opened, guarded, mediaCache)) {
		return false;
	}
	const auto seedKey = Storage::Cache::Key{
		0x4641494c4544494eULL,
		0x495449414c534545ULL,
	};
	const auto seed = AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
		opened.put(seedKey, QByteArray("pre-open protected cache seed"),
				   std::move(done));
	});
	if (!CacheOperationSucceeded(seed)) {
		return false;
	}
	opened.sync();
	const auto closed = AwaitCacheCallback<int>([&](auto done) {
		opened.close([done = std::move(done)]() mutable { done(1); });
	});
	opened.sync();
	if (!closed || (*closed != 1)) {
		return false;
	}
	const auto active = ActiveCacheVersionPath(cachePath);
	const auto protectedTarget
		= mediaCache ? fixtures.mediaCacheRoot : fixtures.cacheRoot;
	const auto saved = active + ".failed-init-original";
	if (active.isEmpty() || QFileInfo::exists(saved)) {
		return false;
	}
	const auto targetEntriesBefore
		= QDir(protectedTarget)
			  .entryList(QDir::AllEntries | QDir::Hidden | QDir::System
						 | QDir::NoDotAndDotDot);
	auto moved = false;
	auto linked = false;
	auto cleanupDone = false;
	auto cleanupSucceeded = true;
	auto cleanup = [&] {
		if (cleanupDone) {
			return cleanupSucceeded;
		}
		const auto linkRemoved = !linked || QFile::remove(active);
		const auto originalRestored = !moved || QDir().rename(saved, active);
		cleanupSucceeded = linkRemoved && originalRestored;
		cleanupDone = true;
		return cleanupSucceeded;
	};
	auto cleanupGuard = gsl::finally([&] { cleanup(); });
	moved = QDir().rename(active, saved);
	linked = moved && QFile::link(protectedTarget, active);
	if (!moved || !linked
		|| !guarded->createSession(RegressionUser(selfId, true, QString()),
								   std::make_unique<Main::SessionSettings>())) {
		return false;
	}
	auto &data = guarded->session().data();
	const auto initializationPending
		= !data.cacheInitializationFinishedForTesting(mediaCache);
	const auto key = Storage::Cache::Key{
		0x4641494c4544494eULL,
		mediaCache ? 0x495449414c4d4544ULL : 0x495449414c434143ULL,
	};
	auto read = std::optional<QByteArray>();
	auto write = std::optional<Storage::Cache::Error>();
	auto &cache = mediaCache ? data.cacheBigFile() : data.cache();
	cache.get(seedKey, [&](QByteArray &&value) { read = std::move(value); });
	cache.put(key, QByteArray("must not reach protected cache"),
			  [&](Storage::Cache::Error error) { write = std::move(error); });
	cache.sync();
	const auto directReadRefused = read && read->isEmpty();
	const auto directAccessRefused
		= write && (write->type == Storage::Cache::Error::Type::IO);
	const auto initializationFinished = WaitForRegressionCondition(
		[&] { return data.cacheInitializationFinishedForTesting(mediaCache); });
	const auto initializationRejected
		= initializationFinished
		  && !data.cacheInitializationAllowedForTesting(mediaCache)
		  && (mediaCache ? (data.cacheBigFileIfAllowed() == nullptr)
						 : (data.cacheIfAllowed() == nullptr));
	const auto targetUnchanged
		= QDir(protectedTarget)
			  .entryList(QDir::AllEntries | QDir::Hidden | QDir::System
						 | QDir::NoDotAndDotDot)
		  == targetEntriesBefore;
	const auto passed = initializationPending && directReadRefused
						&& directAccessRefused && targetUnchanged
						&& initializationRejected;
	std::fprintf(stderr,
				 "Failed cache initialization access regression: cache=%s "
				 "pending=%d direct_read_refused=%d direct_write_refused=%d "
				 "target_unchanged=%d "
				 "initialization_finished=%d rejected=%d.\n",
				 mediaCache ? "media_cache" : "cache", initializationPending,
				 directReadRefused, directAccessRefused, targetUnchanged,
				 initializationFinished, initializationRejected);
	const auto cacheCleaned = cleanup();
	const auto accountCleaned = accountCleanup.cleanup();
	return passed && cacheCleaned && accountCleaned;
}

[[nodiscard]] bool
RunCacheStatisticsInitializationRegression(Main::Domain &domain, UserId selfId,
										   bool mediaCache) {
	const auto fallback = not_null<Main::Account *>(&domain.active());
	const auto guarded = domain.add(MTP::Environment::Production);
	auto accountCleanup = RegressionAccountCleanup(domain, guarded, fallback);
	guarded->mtp().stopForServerEnrollment();
	guarded->setSessionUserId(selfId);
	const auto cachePath = mediaCache ? guarded->local().cacheBigFilePath()
									  : guarded->local().cachePath();
	const auto settings = mediaCache ? guarded->local().cacheBigFileSettings()
									 : guarded->local().cacheSettings();
	auto opened = Storage::Cache::Database(cachePath, settings);
	if (!OpenCache(opened, guarded, mediaCache)) {
		return false;
	}
	const auto seedKey = Storage::Cache::Key{
		0x4341434845535441ULL,
		mediaCache ? 0x54534d4544494131ULL : 0x5453434143484531ULL,
	};
	constexpr auto kSeedTag = uint8(93);
	const auto payload = QByteArray("cache statistics initialization seed");
	const auto seed = AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
		opened.put(seedKey,
				   Storage::Cache::Database::TaggedValue(QByteArray(payload),
														 kSeedTag),
				   std::move(done));
	});
	if (!CacheOperationSucceeded(seed)) {
		return false;
	}
	opened.sync();
	const auto closed = AwaitCacheCallback<int>([&](auto done) {
		opened.close([done = std::move(done)]() mutable { done(1); });
	});
	opened.sync();
	if (!closed || (*closed != 1)) {
		return false;
	}
	if (!guarded->createSession(RegressionUser(selfId, true, QString()),
								std::make_unique<Main::SessionSettings>())) {
		return false;
	}
	auto &data = guarded->session().data();
	auto received = std::optional<Storage::Cache::Database::Stats>();
	auto lifetime = rpl::lifetime();
	data.cacheStatsOnMain(mediaCache)
		| rpl::on_next(
			[&](Storage::Cache::Database::Stats &&stats) {
				received = std::move(stats);
			},
			lifetime);
	const auto subscribedBeforeInitialization = !received.has_value();
	const auto receivedSeededStats = WaitForRegressionCondition([&] {
		if (!received) {
			return false;
		}
		const auto i = received->tagged.find(kSeedTag);
		return (i != end(received->tagged)) && (i->second.count > 0)
			   && (i->second.totalSize >= payload.size());
	});
	const auto initializationAllowed
		= data.cacheInitializationAllowedForTesting(mediaCache);
	const auto passed = subscribedBeforeInitialization && receivedSeededStats
						&& initializationAllowed;
	if (!passed) {
		std::fprintf(stderr,
					 "Cache statistics initialization regression failed: "
					 "media_cache=%d pending=%d stats=%d allowed=%d.\n",
					 mediaCache, subscribedBeforeInitialization,
					 receivedSeededStats, initializationAllowed);
	}
	return passed && accountCleanup.cleanup();
}
#endif

[[nodiscard]] Main::Account *
FindAuthorizationBlockedAccount(const Main::Domain &domain) {
	for (const auto &[index, account] : domain.accounts()) {
		if (account->local().mtpAuthorizationWriteFailed()) {
			return account.get();
		}
	}
	return nullptr;
}

[[nodiscard]] MTPUser RegressionUser(UserId id, bool self, const QString &phone,
									 bool premium) {
	const auto flags
		= (self ? MTPDuser::Flag::f_self : MTPDuser::Flag())
		  | (phone.isEmpty() ? MTPDuser::Flag() : MTPDuser::Flag::f_phone)
		  | (premium ? MTPDuser::Flag::f_premium : MTPDuser::Flag());
	return MTP_user(MTP_flags(flags), MTP_long(id.bare), MTPlong(),
					MTP_string(u"Regression"_q), MTPstring(), MTPstring(),
					MTP_string(phone), MTPUserProfilePhoto(), MTPUserStatus(),
					MTPint(), MTP_vector<MTPRestrictionReason>(0), MTPstring(),
					MTPstring(), MTPEmojiStatus(), MTP_vector<MTPUsername>(0),
					MTPRecentStory(), MTPPeerColor(), MTPPeerColor(), MTPint(),
					MTPlong(), MTPlong(), MTPlong());
}

[[nodiscard]] bool RunMainDcReconnectDifferenceUnreadRegression(
	not_null<Main::Account *> account) {
	auto &session = account->session();
	const auto senderId = UserId(2388);
	const auto senderPeer = peerFromUser(senderId);
	const auto messageId = MsgId(2388001);
	auto history = session.data().history(senderPeer);
	if (!history->folderKnown()) {
		history->setFolder(session.data().folder(FolderId(0)));
	}
	history->setUnreadCount(0);
	if (session.data().message(senderPeer, messageId)) {
		return false;
	}
	// Model a signed-in session whose initial updates.getState has completed.
	session.updates().completeInitialStateForRegressionTest(1);
	if (session.updates().requestingDifference()) {
		return false;
	}

	auto capture = ChannelSaveRequestCapture{
		.instance = &account->mtp(),
	};
	const auto restoreCapture = gsl::finally(
		[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
			gChannelSaveRequestCapture = previous;
		});
	const auto mainDc = account->mtp().mainDcId();
	const auto restoreConnection = gsl::finally(
		[&] { account->mtp().onStateChange(mainDc, MTP::DisconnectedState); });
	account->mtp().onStateChange(mainDc, MTP::ConnectedState);
	account->mtp().onStateChange(mainDc, MTP::DisconnectedState);
	account->mtp().onStateChange(mainDc, MTP::ConnectedState);

	const auto flags
		= MTPDmessage::Flag::f_from_id | MTPDmessage::Flag::f_silent;
	const auto missed = MTP_message(
		MTP_flags(flags), MTP_int(int(messageId.bare)), peerToMTP(senderPeer),
		MTPint(), MTPstring(), peerToMTP(senderPeer), MTPPeer(),
		MTPMessageFwdHeader(), MTP_long(0), MTPlong(), MTPPeer(),
		MTPMessageReplyHeader(), MTP_int(int(base::unixtime::now())),
		MTP_string(u"message received during reconnect"_q),
		MTP_messageMediaEmpty(), MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>(), MTP_int(0), MTP_int(0),
		MTPMessageReplies(), MTP_int(0), MTPstring(), MTPlong(),
		MTPMessageReactions(), MTPVector<MTPRestrictionReason>(), MTP_int(0),
		MTPint(), MTPlong(), MTPFactCheck(), MTPint(), MTPlong(),
		MTPSuggestedPost(), MTPint(), MTPstring(), MTPRichMessage());
	const auto difference = MTP_updates_difference(
		MTP_vector<MTPMessage>({missed}), MTP_vector<MTPEncryptedMessage>(0),
		MTP_vector<MTPUpdate>(0), MTP_vector<MTPChat>(0),
		MTP_vector<MTPUser>({
			RegressionUser(senderId, false, u"2388"_q),
		}),
		MTP_updates_state(MTP_int(1), MTP_int(0),
						  MTP_int(int(base::unixtime::now())), MTP_int(0),
						  MTP_int(1)));
	if (!ReplyToReconnectDifferenceForRegressionTest(capture, difference)) {
		return false;
	}
	const auto item = session.data().message(senderPeer, messageId);
	return item && item->unread(history) && history->lastMessage() == item
		   && history->unreadCount() == 1;
}

[[nodiscard]] bool
SetRegressionSessionPremium(not_null<Main::Session *> session, UserId selfId,
							bool premium) {
	session->data().processUsers(MTP_vector<MTPUser>({
		RegressionUser(selfId, true, QString(), premium),
	}));
	return session->premium() == premium;
}

[[nodiscard]] MTPmessages_ChatFull
RegressionChatFullReply(ChatId chatId, int version, QString selfPhone,
						UserId creatorId, bool memberIsAdmin = false,
						bool selfPremium = false) {
	const auto memberId = (creatorId == UserId(1)) ? UserId(2) : UserId(1);
	const auto member
		= memberIsAdmin
			  ? MTP_chatParticipantAdmin(
					MTP_flags(MTPDchatParticipantAdmin::Flags()),
					MTP_long(memberId.bare), MTP_long(creatorId.bare),
					MTP_int(0), MTP_string(QString()))
			  : MTP_chatParticipant(MTP_flags(MTPDchatParticipant::Flags()),
									MTP_long(memberId.bare),
									MTP_long(creatorId.bare), MTP_int(0),
									MTP_string(QString()));
	const auto participants = MTP_chatParticipants(
		MTP_long(chatId.bare),
		MTP_vector<MTPChatParticipant>({
			MTP_chatParticipantCreator(
				MTP_flags(MTPDchatParticipantCreator::Flags()),
				MTP_long(creatorId.bare), MTP_string(QString())),
			member,
			MTP_chatParticipant(MTP_flags(MTPDchatParticipant::Flags()),
								MTP_long(UserId(9).bare),
								MTP_long(UserId(1).bare), MTP_int(0),
								MTP_string(QString())),
		}),
		MTP_int(version));
	const auto notifySettings = MTP_peerNotifySettings(
		MTP_flags(MTPDpeerNotifySettings::Flags()), MTP_boolFalse(),
		MTP_boolFalse(), MTP_int(0), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault(),
		MTP_boolFalse(), MTP_boolFalse(), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault());
	const auto fullChat = MTP_chatFull(
		MTP_flags(MTPDchatFull::Flags()), MTP_long(chatId.bare),
		MTP_string(QString()), participants, MTP_photoEmpty(MTP_long(0)),
		notifySettings, MTPExportedChatInvite(), MTP_vector<MTPBotInfo>(0),
		MTPint(), MTPint(), MTPInputGroupCall(), MTPint(), MTPPeer(),
		MTPstring(), MTPint(), MTP_vector<MTPlong>(0), MTP_chatReactionsNone(),
		MTPint());
	return MTP_messages_chatFull(
		fullChat, MTP_vector<MTPChat>(0),
		MTP_vector<MTPUser>({
			RegressionUser(UserId(1), true, selfPhone, selfPremium),
			RegressionUser(UserId(2), false, u"2"_q),
			RegressionUser(UserId(9), false, u"9"_q),
		}));
}

[[nodiscard]] MTPmessages_ChatFull
RegressionStockChatFullReply(ChatId chatId, int version, QString selfPhone,
							 UserId creatorId, bool memberIsAdmin = false) {
	return RegressionChatFullReply(chatId, version, std::move(selfPhone),
								   creatorId, memberIsAdmin, true);
}

// A bot peer for the webview fixtures: the bot flag plus a bot info
// version make UserData::isBot() true, which is what the deferred completion
// of an app open requires before it builds the app. It carries no
// username, so a username lookup misses it and the deferred path is taken.
[[nodiscard]] MTPUser RegressionBotUser(UserId id) {
	return MTP_user(MTP_flags(MTPDuser::Flag::f_bot), MTP_long(id.bare),
					MTPlong(), MTP_string(u"Regression Bot"_q), MTPstring(),
					MTPstring(), MTPstring(), MTPUserProfilePhoto(),
					MTPUserStatus(), MTP_int(1),
					MTP_vector<MTPRestrictionReason>(0), MTPstring(),
					MTPstring(), MTPEmojiStatus(), MTP_vector<MTPUsername>(0),
					MTPRecentStory(), MTPPeerColor(), MTPPeerColor(), MTPint(),
					MTPlong(), MTPlong(), MTPlong());
}

[[nodiscard]] MTPMessage RegressionPlainTextMessage(int id, PeerId sender,
													PeerId peer, QString text) {
	return MTP_message(
		MTP_flags(MTPDmessage::Flag::f_from_id | MTPDmessage::Flag::f_out),
		MTP_int(id), peerToMTP(sender), MTPint(), MTPstring(), peerToMTP(peer),
		MTPPeer(), MTPMessageFwdHeader(), MTP_long(0), MTPlong(), MTPPeer(),
		MTPMessageReplyHeader(), MTP_int(1), MTP_string(std::move(text)),
		MTP_messageMediaEmpty(), MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>(), MTP_int(0), MTP_int(0),
		MTPMessageReplies(), MTP_int(0), MTPstring(), MTPlong(),
		MTPMessageReactions(), MTPVector<MTPRestrictionReason>(), MTP_int(0),
		MTPint(), MTPlong(), MTPFactCheck(), MTPint(), MTPlong(),
		MTPSuggestedPost(), MTPint(), MTPstring(), MTPRichMessage());
}

// A username open on the session that owns it, taken session by session so
// that no reference can outlive the session it was bound to.
[[nodiscard]] bool
OpenMiniAppByUsername(not_null<Main::Session *> session,
					  not_null<Window::SessionController *> controller) {
	return session->attachWebView().openByUsername(
		controller, Api::SendAction(session->data().history(session->user())),
		u"regression_bot"_q, QString(), false);
}

[[nodiscard]] bool HasParticipant(not_null<ChatData *> chat, UserId id) {
	return std::any_of(
		chat->participants.begin(), chat->participants.end(),
		[id](not_null<UserData *> user) { return peerToUser(user->id) == id; });
}

[[nodiscard]] bool HasExpectedParticipants(not_null<ChatData *> chat,
										   UserId creatorId) {
	return (chat->participants.size() == 3) && (chat->creator == creatorId)
		   && HasParticipant(chat, UserId(1)) && HasParticipant(chat, UserId(2))
		   && HasParticipant(chat, UserId(9));
}

// Counters that make a mini-app open observable: the shared unavailable-server
// toast, the app requests that create a webview instance, the activations of an
// instance, the username resolves that precede an app request, and the live
// instances. Read straight from the owning session, so a refusal that returns
// false after sending a request or activating an instance cannot pass.
struct WebViewOpenCounters {
	int instances = 0;
	int requests = 0;
	int activations = 0;
	int resolves = 0;
	int toasts = 0;
};

[[nodiscard]] WebViewOpenCounters
ReadWebViewOpenCounters(not_null<Main::Session *> session) {
	const auto &webView = session->attachWebView();
	return {
		.instances = webView.liveInstancesCountForRegressionTest(),
		.requests = webView.appRequestCountForRegressionTest(),
		.activations = webView.appActivateCountForRegressionTest(),
		.resolves = webView.usernameResolveCountForRegressionTest(),
		.toasts = webView.unavailableToastCountForRegressionTest(),
	};
}

[[nodiscard]] bool WebViewOpenDeltaMatches(const char *stage,
										   const WebViewOpenCounters &before,
										   const WebViewOpenCounters &after,
										   int toasts, int requests,
										   int activations, int resolves,
										   int instances) {
	if (((after.toasts - before.toasts) == toasts)
		&& ((after.requests - before.requests) == requests)
		&& ((after.activations - before.activations) == activations)
		&& ((after.resolves - before.resolves) == resolves)
		&& ((after.instances - before.instances) == instances)) {
		return true;
	}
	std::fprintf(stderr,
				 "Mini-app open regression %s: toasts %d->%d, requests %d->%d, "
				 "activations %d->%d, resolves %d->%d, instances %d->%d "
				 "(expected +%d toasts, +%d requests, +%d activations, "
				 "+%d resolves, +%d instances)\n",
				 stage, before.toasts, after.toasts, before.requests,
				 after.requests, before.activations, after.activations,
				 before.resolves, after.resolves, before.instances,
				 after.instances, toasts, requests, activations, resolves,
				 instances);
	return false;
}

// Every entry class of the accepted matrix runs through the one gate all of
// them share: the keyboard WebView button, the SimpleWebView button, the
// inline switch, app and bot-profile links, the attachment link and attach
// menu, the Apps tab, the bot menu, game callbacks, the profile entry, age
// verification, and the invitation link. It returns how many opens the
// session accepted.
constexpr int kRegressionEntryClassCount = 13;

[[nodiscard]] bool SettingsSearchHasEntry(
	const std::vector<Settings::Builder::SearchEntry> &entries,
	const QString &id) {
	return std::any_of(entries.begin(), entries.end(),
					   [&](const auto &entry) { return entry.id == id; });
}

[[nodiscard]] bool SettingsSearchHasPaidEntry(
	const std::vector<Settings::Builder::SearchEntry> &entries) {
	return std::any_of(entries.begin(), entries.end(), [](const auto &entry) {
		return entry.section == Settings::PremiumId()
			   || entry.section == Settings::CreditsId()
			   || entry.section == Settings::CurrencyId()
			   || entry.section == Settings::BusinessId()
			   || entry.id.startsWith(u"premium/"_q)
			   || entry.id.startsWith(u"stars/"_q)
			   || entry.id.startsWith(u"business/"_q)
			   || entry.id == u"main/premium"_q || entry.id == u"main/credits"_q
			   || entry.id == u"main/currency"_q
			   || entry.id == u"main/business"_q
			   || entry.id == u"main/send-gift"_q;
	});
}

[[nodiscard]] bool SettingsSearchHasSectionTitle(
	const std::vector<Settings::Builder::SearchEntry> &entries,
	Settings::Type section) {
	return std::any_of(entries.begin(), entries.end(), [&](const auto &entry) {
		return entry.id.isEmpty() && entry.section == section;
	});
}

[[nodiscard]] bool
SettingsSearchMatchesExpected(not_null<Main::Session *> session,
							  bool paidSupported, bool bioSupported,
							  bool botAppsSupported) {
	const auto entries
		= Settings::Builder::SearchRegistry::Instance().collectAll(session);
	const auto hasPaid = SettingsSearchHasPaidEntry(entries);
	const auto hasPrivacy
		= SettingsSearchHasEntry(entries, u"privacy/last_seen"_q);
	const auto hasBio = SettingsSearchHasEntry(entries, u"edit/bio"_q);
	const auto hasChatAutomation
		= SettingsSearchHasEntry(entries, u"edit/chat-automation"_q);
	const auto callsSupported = session->callsSupported();
	const auto hasCallsAcceptEntry
		= SettingsSearchHasEntry(entries, u"calls/accept"_q);
	const auto hasCallsNotificationsSection
		= SettingsSearchHasEntry(entries, u"notifications/calls"_q);
	const auto hasCallsNotificationsAcceptEntry
		= SettingsSearchHasEntry(entries, u"notifications/calls/accept"_q);
	const auto privacyCallsExpected
		= callsSupported
		  && Settings::details::IsPrivacyKeySupported(
			  Api::UserPrivacy::Key::Calls);
	const auto hasPrivacyCallsEntry
		= SettingsSearchHasEntry(entries, u"privacy/calls"_q);
	const auto hasAcceptCallSectionKeyword
		= std::any_of(entries.begin(), entries.end(), [](const auto &entry) {
			  return (entry.id == u"calls/other"_q)
					 && entry.keywords.contains(u"accept"_q);
		  });
	const auto hasSystemPreferencesEntry
		= SettingsSearchHasEntry(entries, u"calls/system-prefs"_q);
	const auto hasYourColorEntry
		= SettingsSearchHasEntry(entries, u"edit/your-color"_q);
	const auto hasPeerColorEntry
		= SettingsSearchHasEntry(entries, u"chat/peer-color"_q);
	const auto hasPrivacyGiftsEntry
		= SettingsSearchHasEntry(entries, u"privacy/gifts"_q);
	const auto hasStockPaidRows
		= SettingsSearchHasEntry(entries, u"premium/no_ads"_q)
		  && SettingsSearchHasEntry(entries, u"stars/gift"_q)
		  && SettingsSearchHasEntry(entries, u"business/sponsored"_q)
		  && SettingsSearchHasEntry(entries, u"main/premium"_q)
		  && SettingsSearchHasEntry(entries, u"main/credits"_q)
		  && SettingsSearchHasEntry(entries, u"main/currency"_q)
		  && SettingsSearchHasEntry(entries, u"main/business"_q)
		  && SettingsSearchHasSectionTitle(entries, Settings::PremiumId())
		  && SettingsSearchHasSectionTitle(entries, Settings::CreditsId())
		  && SettingsSearchHasSectionTitle(entries, Settings::BusinessId());
	const auto matches
		= hasPaid == paidSupported && hasPrivacy && (hasBio == bioSupported)
		  && (hasChatAutomation == botAppsSupported)
		  && (hasCallsAcceptEntry == callsSupported)
		  && (hasCallsNotificationsSection == callsSupported)
		  && (hasCallsNotificationsAcceptEntry == callsSupported)
		  && (hasPrivacyCallsEntry == privacyCallsExpected)
		  && (callsSupported || !hasAcceptCallSectionKeyword)
		  && hasSystemPreferencesEntry && (hasYourColorEntry == paidSupported)
		  && (hasPeerColorEntry == paidSupported)
		  && (paidSupported || !hasPrivacyGiftsEntry)
		  && (!paidSupported || hasStockPaidRows);
	if (!matches) {
		std::fprintf(
			stderr,
			"Settings search regression failed: paid=%d expected=%d, "
			"privacy=%d, bio=%d expected=%d, chat-automation=%d "
			"expected=%d, calls-accept=%d, calls-notifications=%d, "
			"calls-notifications-accept=%d, privacy-calls=%d expected=%d, "
			"call-accept-keyword=%d, system-prefs=%d, your-color=%d, "
			"peer-color=%d, privacy-gifts=%d, stock-rows=%d.\n",
			hasPaid, paidSupported, hasPrivacy, hasBio, bioSupported,
			hasChatAutomation, botAppsSupported, hasCallsAcceptEntry,
			hasCallsNotificationsSection, hasCallsNotificationsAcceptEntry,
			hasPrivacyCallsEntry, privacyCallsExpected,
			hasAcceptCallSectionKeyword, hasSystemPreferencesEntry,
			hasYourColorEntry, hasPeerColorEntry, hasPrivacyGiftsEntry,
			hasStockPaidRows);
	}
	return matches;
}

template <typename Predicate>
[[nodiscard]] bool WaitForRegressionCondition(Predicate condition,
											  int timeoutMs,
											  int pollIntervalMs) {
	if (condition()) {
		return true;
	}
	auto loop = QEventLoop();
	auto timeout = QTimer();
	auto poll = QTimer();
	timeout.setSingleShot(true);
	poll.setInterval(pollIntervalMs);
	QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
		if (condition()) {
			loop.quit();
		}
	});
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
	poll.start();
	timeout.start(timeoutMs);
	loop.exec();
	poll.stop();
	return condition();
}

void LogWindowActivationForRegression(Core::Application &app,
									  not_null<Window::Controller *> window) {
	const auto widget = window->widget();
	Platform::LogWindowActivationStateForRegression(widget);
	const auto focusWindow = QGuiApplication::focusWindow();
	const auto targetWindow = widget->windowHandle();
	std::fprintf(
		stderr,
		"Window activation regression diagnostics: app-active-window=%p "
		"target-controller=%p focus-window=%p target-window-handle=%p "
		"focus-is-target=%d target-active=%d target-window-state=%d "
		"target-visible=%d.\n",
		static_cast<void *>(app.activeWindow()),
		static_cast<void *>(window.get()), static_cast<void *>(focusWindow),
		static_cast<void *>(targetWindow), focusWindow == targetWindow,
		widget->isActiveWindow(), static_cast<int>(widget->windowState()),
		widget->isVisible());
}

enum class WindowActivationForRegressionResult {
	Activated,
	AppInactive,
	Failed,
};

[[nodiscard]] bool
IsWindowActiveForRegression(Core::Application &app,
							not_null<Window::Controller *> window,
							bool requirePrimary = false) {
	const auto widget = window->widget();
	return Platform::IsApplicationActiveForRegression()
		   && widget->isActiveWindow() && widget->isVisible()
		   && !(widget->windowState() & Qt::WindowMinimized)
		   && (app.activeWindow() == window.get())
		   && (!requirePrimary || (app.activePrimaryWindow() == window.get()));
}

[[nodiscard]] WindowActivationForRegressionResult
ActivateWindowForRegression(Core::Application &app,
							not_null<Window::Controller *> window,
							bool requirePrimary = false) {
	const auto isActive = [&] {
		return IsWindowActiveForRegression(app, window, requirePrimary);
	};
	auto retry = QTimer();
	retry.setInterval(100);
	QObject::connect(&retry, &QTimer::timeout, &retry, [&] {
		if (!isActive()) {
			window->activate();
		}
	});
	retry.start();
	window->activate();
	const auto timeoutMs
		= Platform::IsApplicationActiveForRegression() ? 5000 : 500;
	const auto activated = WaitForRegressionCondition(isActive, timeoutMs);
	retry.stop();
	if (!activated) {
		LogWindowActivationForRegression(app, window);
		if (!Platform::IsApplicationActiveForRegression()) {
			std::fprintf(
				stderr,
				"Settings deep link activation unavailable: "
				"AppKit app remained inactive during focus verification. "
				"Waited %d ms.\n",
				timeoutMs);
			return WindowActivationForRegressionResult::AppInactive;
		}
	}
	return activated ? WindowActivationForRegressionResult::Activated
					 : WindowActivationForRegressionResult::Failed;
}

[[nodiscard]] bool
ShownInfoSectionMatches(not_null<Window::SessionController *> controller,
						Fn<bool(const Info::Section &)> matches) {
	const auto widgets = controller->widget()->findChildren<QWidget *>();
	for (const auto widget : widgets) {
		const auto wrap = dynamic_cast<Info::WrapWidget *>(widget);
		if (wrap && wrap->isVisible()
			&& matches(wrap->controller()->section())) {
			return true;
		}
	}
	return false;
}

struct SettingsDeepLinkInfoCounts {
	int wraps = 0;
	int visibleWraps = 0;
	int notHiddenWraps = 0;
	int settingsWraps = 0;
	const void *settingsWrap = nullptr;
	const void *settingsType = nullptr;
	int informationWraps = 0;
	int visibleInformationWraps = 0;
	int notHiddenInformationWraps = 0;
	int storiesWraps = 0;
};

[[nodiscard]] SettingsDeepLinkInfoCounts CountSettingsDeepLinkInfoSections(
	not_null<Window::SessionController *> controller) {
	auto result = SettingsDeepLinkInfoCounts();
	const auto widgets = controller->widget()->findChildren<QWidget *>();
	for (const auto widget : widgets) {
		const auto wrap = dynamic_cast<Info::WrapWidget *>(widget);
		if (!wrap) {
			continue;
		}
		++result.wraps;
		const auto visible = wrap->isVisible();
		const auto notHidden = !wrap->isHidden();
		result.visibleWraps += visible;
		result.notHiddenWraps += notHidden;
		const auto &section = wrap->controller()->section();
		if (section.type() == Info::Section::Type::Settings) {
			++result.settingsWraps;
			result.settingsWrap = static_cast<const void *>(wrap);
			result.settingsType
				= static_cast<const void *>(section.settingsType().get());
			if (section.settingsType() == Settings::InformationId()) {
				++result.informationWraps;
				result.visibleInformationWraps += visible;
				result.notHiddenInformationWraps += notHidden;
			}
		} else if (section.type() == Info::Section::Type::Stories) {
			++result.storiesWraps;
		}
	}
	return result;
}

[[nodiscard]] bool
ShownStoriesSection(not_null<Window::SessionController *> controller) {
	return ShownInfoSectionMatches(
		controller, [](const Info::Section &section) {
			return (section.type() == Info::Section::Type::Stories);
		});
}

template <typename Condition>
[[nodiscard]] bool WaitForSettingsDeepLinkCondition(Condition condition) {
	if (condition()) {
		return true;
	}
	auto loop = QEventLoop();
	auto poll = QTimer();
	auto deadline = QTimer();
	poll.setInterval(10);
	deadline.setSingleShot(true);
	QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
		if (condition()) {
			loop.quit();
		}
	});
	QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
	poll.start();
	deadline.start(1000);
	loop.exec();
	poll.stop();
	deadline.stop();
	return condition();
}

[[nodiscard]] bool RunSettingsDeepLinkRefusalRegression(
	Core::Application &app, not_null<Main::Account *> stock,
	not_null<Main::Account *> pinned, not_null<Main::Account *> blocked,
	not_null<Main::Account *> restoredBlocked,
	not_null<Window::SessionController *> stockController,
	not_null<Window::SessionController *> pinnedController,
	not_null<Window::SessionController *> blockedController) {
	const auto routes = std::vector<QString>{
		u"tg://settings/premium"_q,
		u"tg://settings/PREMIUM"_q,
		u"tg://settings/premium/x"_q,
		u"tg://settings/stars"_q,
		u"tg://settings/stars/top-up"_q,
		u"tg://settings/stars/stats"_q,
		u"tg://settings/stars/gift"_q,
		u"tg://settings/stars/earn"_q,
		u"tg://settings/stars/unlisted"_q,
		u"tg://settings/ton"_q,
		u"tg://settings/ton/x"_q,
		u"tg://settings/business"_q,
		u"tg://settings/business/do-not-hide-ads"_q,
		u"tg://settings/business/unlisted"_q,
		u"tg://settings/send-gift"_q,
		u"tg://settings/send-gift/x"_q,
		u"tg://settings/send-gift/self"_q,
		u"tg://settings/send-gift/self/x"_q,
		u"tg://settings/emoji-status"_q,
		u"tg://chats/emoji-status"_q,
		u"tg://settings/profile-color"_q,
		u"tg://settings/profile-color/name"_q,
		u"tg://settings/profile-color/profile/use-gift"_q,
		u"tg://settings/appearance/your-color"_q,
		u"tg://settings/appearance/your-color/name/add-icons"_q,
		u"tg://settings/edit/your-color"_q,
		u"tg://settings/privacy/gifts"_q,
		u"tg://settings/privacy/gifts/always"_q,
	};
	const auto storyRoutes = std::vector<QString>{
		u"tg://settings/my-profile/posts"_q,
		u"tg://settings/my-profile/posts/add-album"_q,
		u"tg://settings/my-profile/archived-posts"_q,
		u"tg://settings/MY-PROFILE/ARCHIVED-POSTS"_q,
	};
	const auto sameUserId
		= stock->session().uniqueId() == pinned->session().uniqueId()
		  && pinned->session().uniqueId() == blocked->session().uniqueId();
	const auto stockPaidSupported = stock->session().paidFeaturesSupported();
	const auto customPaidUnsupported
		= !pinned->session().paidFeaturesSupported();
	const auto blockedPaidUnsupported
		= !blocked->session().paidFeaturesSupported();
	const auto restoredBlockedIsDistinct
		= (restoredBlocked.get() != stock.get())
		  && (restoredBlocked.get() != pinned.get())
		  && (restoredBlocked.get() != blocked.get());
	const auto restoredBlockedHasNoSession = !restoredBlocked->sessionExists();
	const auto restoredBlockedConfigBlocked
		= restoredBlocked->mtp().config().blocked();
	const auto restoredBlockedHasNoCustomConfig
		= !restoredBlocked->mtp().dcOptions().hasCustomServer();
	const auto restoredBlockedHasNoStoredCustom
		= !restoredBlocked->local().hasStoredCustomServer();
	const auto restoredBlockedPinStateKnown
		= !restoredBlocked->local().customServerPinUnknown();
	const auto restoredBlockedAuthorizationFailed
		= restoredBlocked->local().mtpAuthorizationWriteFailed();
	const auto restoredBlockedNetworkAllowed
		= restoredBlocked->mtp().isServerEnrollmentNetworkAllowed();
	const auto restoredBlockedWithoutPin
		= restoredBlockedHasNoSession && restoredBlockedConfigBlocked
		  && restoredBlockedHasNoCustomConfig
		  && restoredBlockedHasNoStoredCustom && restoredBlockedPinStateKnown
		  && restoredBlockedAuthorizationFailed
		  && !restoredBlockedNetworkAllowed;
	const auto customIsPinned = pinned->mtp().dcOptions().hasCustomServer();
	const auto customIsUnblocked = !pinned->mtp().dcOptions().blocked();
	const auto blockedHasNoCustomConfig
		= !blocked->mtp().dcOptions().hasCustomServer();
	const auto blockedConfigBlocked = blocked->mtp().dcOptions().blocked();
	const auto blockedHasNoStoredCustom
		= !blocked->local().hasStoredCustomServer();
	const auto blockedPinStateKnown
		= !blocked->local().customServerPinUnknown();
	const auto stockControllerOwnsSession
		= (&stockController->session() == &stock->session());
	const auto customControllerOwnsSession
		= (&pinnedController->session() == &pinned->session());
	const auto blockedControllerOwnsSession
		= (&blockedController->session() == &blocked->session());
	const auto configured
		= sameUserId && stockPaidSupported && customPaidUnsupported
		  && blockedPaidUnsupported && restoredBlockedIsDistinct
		  && restoredBlockedWithoutPin && customIsPinned && customIsUnblocked
		  && blockedHasNoCustomConfig && blockedConfigBlocked
		  && blockedHasNoStoredCustom && blockedPinStateKnown
		  && stockControllerOwnsSession && customControllerOwnsSession
		  && blockedControllerOwnsSession;
	std::fprintf(
		stderr,
		"Settings deep link fixture checks: same_user=%d stock_paid=%d "
		"custom_paid_unsupported=%d blocked_paid_unsupported=%d "
		"restored_distinct=%d restored_no_session=%d restored_blocked=%d "
		"restored_no_custom_config=%d restored_no_stored_custom=%d "
		"restored_pin_state_known=%d restored_auth_failed=%d "
		"restored_network_allowed=%d "
		"custom_pinned=%d custom_unblocked=%d blocked_no_custom_config=%d "
		"blocked_config_blocked=%d blocked_no_stored_custom=%d "
		"blocked_pin_state_known=%d controllers=%d/%d/%d.\n",
		sameUserId, stockPaidSupported, customPaidUnsupported,
		blockedPaidUnsupported, restoredBlockedIsDistinct,
		restoredBlockedHasNoSession, restoredBlockedConfigBlocked,
		restoredBlockedHasNoCustomConfig, restoredBlockedHasNoStoredCustom,
		restoredBlockedPinStateKnown, restoredBlockedAuthorizationFailed,
		restoredBlockedNetworkAllowed, customIsPinned, customIsUnblocked,
		blockedHasNoCustomConfig, blockedConfigBlocked,
		blockedHasNoStoredCustom, blockedPinStateKnown,
		stockControllerOwnsSession, customControllerOwnsSession,
		blockedControllerOwnsSession);
	if (!configured) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: session fixtures did not "
			"match stock, custom, blocked, and restored blocked accounts.\n");
		return false;
	}

	const auto previousWindow = app.activeWindow();
	const auto restoreWindows = gsl::finally([&] {
		for (const auto controller : {
				 stockController.get(),
				 pinnedController.get(),
				 blockedController.get(),
			 }) {
			if (controller->isLayerShown()) {
				controller->hideLayer(anim::type::instant);
			}
			controller->clearSectionStack(Window::SectionShow(
				anim::type::instant, anim::activation::background));
		}
		if (previousWindow) {
			previousWindow->activate();
		}
	});
	const auto resetController
		= [](not_null<Window::SessionController *> controller) {
			  if (controller->isLayerShown()) {
				  controller->hideLayer(anim::type::instant);
			  }
			  controller->clearSectionStack(Window::SectionShow(
				  anim::type::instant, anim::activation::background));
		  };
	for (const auto &controller : {
			 stockController,
			 pinnedController,
			 blockedController,
		 }) {
		resetController(controller);
	}
	QCoreApplication::processEvents();
	for (const auto &controller : {
			 stockController,
			 pinnedController,
			 blockedController,
		 }) {
		if (controller->content()->isMainSectionShown()
			|| controller->isLayerShown()) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: test window did not "
				"start at its base section.\n");
			return false;
		}
	}

	const auto contextFor
		= [](not_null<Window::SessionController *> controller) {
			  return QVariant::fromValue(ClickHandlerContext{
				  .sessionWindow = base::make_weak(controller.get()),
			  });
		  };
	const auto dispatchRefused = [&](const QString &url,
									 not_null<Window::SessionController *>
										 target,
									 Window::Controller *activeBefore,
									 bool focusCheckAvailable) {
		const auto stockToastBefore
			= stockController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto pinnedToastBefore
			= pinnedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto blockedToastBefore
			= blockedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto handled = app.openLocalUrl(url, contextFor(target));
		QCoreApplication::processEvents();
		const auto targetToastOnly
			= (stockController
				   ->featureUnavailableOnServerToastCallsForRegressionTest()
			   == stockToastBefore + (target.get() == stockController.get()))
			  && (pinnedController
					  ->featureUnavailableOnServerToastCallsForRegressionTest()
				  == pinnedToastBefore
						 + (target.get() == pinnedController.get()))
			  && (blockedController
					  ->featureUnavailableOnServerToastCallsForRegressionTest()
				  == blockedToastBefore
						 + (target.get() == blockedController.get()));
		const auto noPaidUiOpen
			= !stockController->content()->isMainSectionShown()
			  && !pinnedController->content()->isMainSectionShown()
			  && !blockedController->content()->isMainSectionShown()
			  && !stockController->isLayerShown()
			  && !pinnedController->isLayerShown()
			  && !blockedController->isLayerShown();
		const auto activeWindowUnchanged
			= !focusCheckAvailable || (app.activeWindow() == activeBefore);
		const auto refused = handled && targetToastOnly && noPaidUiOpen
							 && activeWindowUnchanged;
		if (!refused) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: route=%s handled=%d "
				"toast-only=%d paid-ui-open=%d "
				"active=%p expected=%p.\n",
				url.toUtf8().constData(), handled, targetToastOnly,
				!noPaidUiOpen, static_cast<void *>(app.activeWindow()),
				static_cast<void *>(activeBefore));
		}
		return refused;
	};
	const auto dispatchMatrix
		= [&](not_null<Window::SessionController *> target,
			  Window::Controller *activeBefore, bool focusCheckAvailable) {
			  for (const auto &url : routes) {
				  if (!dispatchRefused(url, target, activeBefore,
									   focusCheckAvailable)) {
					  return false;
				  }
			  }
			  for (const auto &url : storyRoutes) {
				  if (!dispatchRefused(url, target, activeBefore,
									   focusCheckAvailable)) {
					  return false;
				  }
			  }
			  return true;
		  };
	const auto activateSettingsWindow = [&](Window::Controller *window) {
		Platform::ActivateThisProcess(window->widget());
		return ActivateWindowForRegression(app, window);
	};
	const auto activationFailed
		= [](WindowActivationForRegressionResult result) {
			  return result == WindowActivationForRegressionResult::Failed;
		  };
	const auto prepareMessageLinkContext
		= [&](not_null<Window::SessionController *> target)
		-> std::optional<std::pair<HistoryWidget *, ClickHandlerContext>> {
		const auto self = target->session().user();
		const auto messageId
			= FullMsgId(target->session().userPeerId(), MsgId(0x7e5704));
		resetController(target);
		if (!WaitForRegressionCondition([&] {
				return !target->content()->isMainSectionShown()
					   && !target->content()->isThirdSectionShown()
					   && !target->isLayerShown();
			})) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: custom window did not "
				"return to its base section before Saved Messages setup.\n");
			return std::nullopt;
		}
		target->showPeerHistory(self);
		const auto clickContextReady = [&] {
			const auto historyWidget
				= target->content()->historyWidgetForRegressionTest();
			return historyWidget && (historyWidget->peer() == self.get())
				   && target->content()->isMainSectionShown()
				   && !target->content()->isThirdSectionShown()
				   && !target->isLayerShown()
				   && !target->content()->animatingShow()
				   && !target->content()
						   ->sectionStackCountsForRegressionTest()
						   .mainSectionAnimating
				   && (historyWidget
						   ->prepareClickHandlerContextForRegressionTest(
							   messageId)
						   .sessionWindow.get()
					   == target.get());
		};
		if (!WaitForRegressionCondition(clickContextReady)) {
			const auto historyWidget
				= target->content()->historyWidgetForRegressionTest();
			const auto peerMatches
				= historyWidget && (historyWidget->peer() == self.get());
			const auto contextMatches
				= historyWidget
				  && (historyWidget
						  ->prepareClickHandlerContextForRegressionTest(
							  messageId)
						  .sessionWindow.get()
					  == target.get());
			std::fprintf(
				stderr,
				"Settings deep link Saved Messages readiness: history=%d "
				"peer=%d main-section=%d third-section=%d layer-hidden=%d "
				"click-context=%d window-animating=%d section-animating=%d.\n",
				historyWidget != nullptr, peerMatches,
				target->content()->isMainSectionShown(),
				!target->content()->isThirdSectionShown(),
				!target->isLayerShown(), contextMatches,
				target->content()->animatingShow(),
				target->content()
					->sectionStackCountsForRegressionTest()
					.mainSectionAnimating);
			return std::nullopt;
		}
		const auto historyWidget
			= target->content()->historyWidgetForRegressionTest();
		const auto context
			= historyWidget->prepareClickHandlerContextForRegressionTest(
				messageId);
		if (context.sessionWindow.get() != target.get()) {
			return std::nullopt;
		}
		return std::pair(historyWidget, context);
	};
	const auto makeMessageLinkHandler = [&](const QString &url) {
		const auto messageText = Ui::Text::String(
			st::messageTextStyle,
			TextWithEntities{
				.text = url,
				.entities = {
					EntityInText(EntityType::Url, 0, int(url.size())),
				},
			},
			Ui::ItemTextDefaultOptions(),
			st::msgMinWidth);
		const auto width = messageText.maxWidth();
		const auto height
			= std::max(messageText.countHeight(width), messageText.minHeight());
		for (auto y = 0; y != height; ++y) {
			for (auto x = 0; x != width; ++x) {
				if (const auto link
					= messageText.getState(QPoint(x, y), width).link) {
					return link;
				}
			}
		}
		return ClickHandlerPtr();
	};
	const auto clickMessageLink = [&](const QString &url,
									  not_null<Window::SessionController *>
										  target,
									  not_null<HistoryWidget *> historyWidget,
									  const ClickHandlerContext &messageContext,
									  Window::Controller *activeBefore,
									  bool focusCheckAvailable) {
		const auto before = std::array{
			stockController
				->featureUnavailableOnServerToastCallsForRegressionTest(),
			pinnedController
				->featureUnavailableOnServerToastCallsForRegressionTest(),
			blockedController
				->featureUnavailableOnServerToastCallsForRegressionTest(),
		};
		auto handler = makeMessageLinkHandler(url);
		if (!handler) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: message link had no "
				"click handler for %s.\n",
				url.toUtf8().constData());
			return false;
		}
		ActivateClickHandler(historyWidget->window(), handler,
							 ClickContext{
								 Qt::LeftButton,
								 QVariant::fromValue(messageContext),
							 });
		const auto dispatched = WaitForRegressionCondition([&] {
			const auto current = std::array{
				stockController
					->featureUnavailableOnServerToastCallsForRegressionTest(),
				pinnedController
					->featureUnavailableOnServerToastCallsForRegressionTest(),
				blockedController
					->featureUnavailableOnServerToastCallsForRegressionTest(),
			};
			return current != before;
		});
		const auto after = std::array{
			stockController
				->featureUnavailableOnServerToastCallsForRegressionTest(),
			pinnedController
				->featureUnavailableOnServerToastCallsForRegressionTest(),
			blockedController
				->featureUnavailableOnServerToastCallsForRegressionTest(),
		};
		const auto toastOnly
			= after[0] == before[0]
			  && after[1]
					 == before[1] + (target.get() == pinnedController.get())
			  && after[2]
					 == before[2] + (target.get() == blockedController.get());
		const auto sameMessageView
			= target->content()->historyWidgetForRegressionTest()
				  == historyWidget.get()
			  && (historyWidget->peer() == target->session().user().get())
			  && !target->content()->isThirdSectionShown()
			  && !ShownInfoSectionMatches(
				  target, [](const Info::Section &) { return true; });
		const auto unchanged
			= [&](not_null<Window::SessionController *> controller) {
				  return (controller.get() == target.get())
						 || (!controller->content()->isMainSectionShown()
							 && !controller->isLayerShown());
			  };
		const auto otherWindowsUnchanged = unchanged(stockController)
										   && unchanged(pinnedController)
										   && unchanged(blockedController);
		const auto noPaidUiOpen = sameMessageView && !target->isLayerShown()
								  && otherWindowsUnchanged;
		const auto activeWindowUnchanged
			= !focusCheckAvailable || (app.activeWindow() == activeBefore);
		const auto refused
			= dispatched && toastOnly && noPaidUiOpen && activeWindowUnchanged;
		if (!refused) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: clicked message link="
				"%s toast-only=%d paid-ui-open=%d active=%p expected=%p.\n",
				url.toUtf8().constData(), toastOnly, !noPaidUiOpen,
				static_cast<void *>(app.activeWindow()),
				static_cast<void *>(activeBefore));
		}
		return refused;
	};

	const auto stockWindowActivation
		= activateSettingsWindow(&stockController->window());
	if (activationFailed(stockWindowActivation)) {
		std::fprintf(stderr,
					 "Settings deep link activation counts: active-window=%d "
					 "expected=1.\n",
					 app.activeWindow() == &stockController->window());
		std::fprintf(
			stderr,
			"Settings deep link regression failed: stock window did not "
			"activate before the custom-session matrix.\n");
		return false;
	}
	const auto stockFocusCheckAvailable
		= (stockWindowActivation
		   == WindowActivationForRegressionResult::Activated);
	const auto activeBeforeCustomMatrix = stockFocusCheckAvailable
											  ? &stockController->window()
											  : app.activeWindow();
	if (!dispatchMatrix(pinnedController, activeBeforeCustomMatrix,
						stockFocusCheckAvailable)) {
		return false;
	}
	const auto pinnedWindowActivation
		= activateSettingsWindow(&pinnedController->window());
	if (activationFailed(pinnedWindowActivation)) {
		std::fprintf(stderr,
					 "Settings deep link activation counts: active-window=%d "
					 "expected=1.\n",
					 app.activeWindow() == &pinnedController->window());
		std::fprintf(
			stderr,
			"Settings deep link regression failed: custom window did not "
			"activate before its URL matrix.\n");
		return false;
	}
	const auto pinnedFocusCheckAvailable
		= (pinnedWindowActivation
		   == WindowActivationForRegressionResult::Activated);
	const auto activeBeforePinnedMatrix = pinnedFocusCheckAvailable
											  ? &pinnedController->window()
											  : app.activeWindow();
	if (!dispatchMatrix(pinnedController, activeBeforePinnedMatrix,
						pinnedFocusCheckAvailable)) {
		return false;
	}
	const auto messageRoutes = std::vector<QString>{
		u"tg://settings/premium"_q,
		u"tg://settings/stars"_q,
		u"tg://settings/stars/top-up"_q,
		u"tg://settings/stars/topup"_q,
		u"tg://settings/stars/stats"_q,
		u"tg://settings/stars/gift"_q,
		u"tg://settings/stars/earn"_q,
		u"tg://settings/ton"_q,
		u"tg://settings/business"_q,
		u"tg://settings/business/upgrade"_q,
		u"tg://settings/business/do-not-hide-ads"_q,
		u"tg://settings/send-gift"_q,
		u"tg://settings/send-gift/self"_q,
	};
	const auto stockBeforeBlockedActivation
		= activateSettingsWindow(&stockController->window());
	if (activationFailed(stockBeforeBlockedActivation)) {
		std::fprintf(stderr,
					 "Settings deep link activation counts: active-window=%d "
					 "expected=1.\n",
					 app.activeWindow() == &stockController->window());
		std::fprintf(
			stderr,
			"Settings deep link regression failed: stock window did not "
			"activate before the blocked-session matrix.\n");
		return false;
	}
	const auto blockedMatrixFocusCheckAvailable
		= (stockBeforeBlockedActivation
		   == WindowActivationForRegressionResult::Activated);
	const auto activeBeforeBlockedMatrix = blockedMatrixFocusCheckAvailable
											   ? &stockController->window()
											   : app.activeWindow();
	if (!dispatchMatrix(blockedController, activeBeforeBlockedMatrix,
						blockedMatrixFocusCheckAvailable)) {
		return false;
	}

	const auto pinnedBeforeUnsupportedActivation
		= activateSettingsWindow(&pinnedController->window());
	if (activationFailed(pinnedBeforeUnsupportedActivation)) {
		std::fprintf(stderr,
					 "Settings deep link activation counts: active-window=%d "
					 "expected=1.\n",
					 app.activeWindow() == &pinnedController->window());
		std::fprintf(
			stderr,
			"Settings deep link regression failed: custom window did not "
			"activate before the unsupported-route checks.\n");
		return false;
	}
	const auto ordinaryFocusCheckAvailable
		= (pinnedBeforeUnsupportedActivation
		   == WindowActivationForRegressionResult::Activated);
	{
		const auto pinnedWindow = pinnedController->widget();
		const auto blockedWindow = blockedController->widget();
		const auto pinnedPreviousSize = pinnedWindow->size();
		const auto blockedPreviousSize = blockedWindow->size();
		const auto minimumLayerWidth
			= Info::LayerWidget::MinimalSupportedWidth();
		const auto restoreSizes = gsl::finally([=] {
			pinnedWindow->resize(pinnedPreviousSize);
			blockedWindow->resize(blockedPreviousSize);
			QCoreApplication::processEvents();
		});
		for (const auto &window : {pinnedWindow, blockedWindow}) {
			window->resize(minimumLayerWidth - 1, window->height());
		}
		QCoreApplication::processEvents();
		if (pinnedWindow->width() >= minimumLayerWidth
			|| blockedWindow->width() >= minimumLayerWidth) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: could not constrain "
				"unsupported test windows below Info layer width: "
				"pinned_width=%d blocked_width=%d minimum=%d.\n",
				pinnedWindow->width(), blockedWindow->width(),
				minimumLayerWidth);
			return false;
		}
		const auto ordinaryToastBefore
			= pinnedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		if (!app.openLocalUrl(u"tg://settings"_q,
							  contextFor(pinnedController))) {
			return false;
		}
		const auto
			ordinarySettingsStateRestored = WaitForSettingsDeepLinkCondition([&] {
				return pinnedController->content()->isMainSectionShown()
					   && !pinnedController->isLayerShown()
					   && (pinnedController
							   ->featureUnavailableOnServerToastCallsForRegressionTest()
						   == ordinaryToastBefore)
					   && (!ordinaryFocusCheckAvailable
						   || (app.activeWindow()
							   == &pinnedController->window()));
			});
		const auto ordinarySectionShown
			= pinnedController->content()->isMainSectionShown();
		const auto ordinaryLayerHidden = !pinnedController->isLayerShown();
		const auto ordinaryToastUnchanged
			= (pinnedController
				   ->featureUnavailableOnServerToastCallsForRegressionTest()
			   == ordinaryToastBefore);
		const auto ordinaryWindowActive
			= (app.activeWindow() == &pinnedController->window());
		const auto ordinaryFocusBehaviorMatches
			= !ordinaryFocusCheckAvailable || ordinaryWindowActive;
		if (!ordinarySettingsStateRestored || !ordinarySectionShown
			|| !ordinaryLayerHidden || !ordinaryToastUnchanged
			|| !ordinaryFocusBehaviorMatches) {
			LogWindowActivationForRegression(app, &pinnedController->window());
			std::fprintf(
				stderr,
				"Settings deep link ordinary Settings counts: section=%d "
				"layer-hidden=%d toast-unchanged=%d active-window=%d "
				"focus-check=%d expected-section-layer-toast-focus=1/1/1/1.\n",
				ordinarySectionShown, ordinaryLayerHidden,
				ordinaryToastUnchanged, ordinaryWindowActive,
				ordinaryFocusCheckAvailable);
			std::fprintf(
				stderr,
				"Settings deep link regression failed: ordinary Settings link "
				"lost its section or focus behavior.\n");
			return false;
		}
		if (!ordinaryFocusCheckAvailable) {
			std::fprintf(stderr,
						 "Settings deep link native focus assertion skipped: "
						 "AppKit app is inactive.\n");
		}
		pinnedController->clearSectionStack(Window::SectionShow(
			anim::type::instant, anim::activation::background));
		QCoreApplication::processEvents();

		for (const auto &controller : {pinnedController, blockedController}) {
			const auto toastBefore
				= controller
					  ->featureUnavailableOnServerToastCallsForRegressionTest();
			const auto storiesSupported
				= controller->session().storiesSupported();
			const auto routeCountsBefore
				= GetSettingsDeepLinkRouteCountsForRegressionTest(
					controller.get());
			if (!app.openLocalUrl(u"tg://settings/my-profile"_q,
								  contextFor(controller))) {
				return false;
			}
			const auto routeCountsAfter
				= GetSettingsDeepLinkRouteCountsForRegressionTest(
					controller.get());
			const auto myProfileRouteCount = routeCountsAfter.myProfileRoute
											 - routeCountsBefore.myProfileRoute;
			const auto informationFallbackCount
				= routeCountsAfter.informationFallback
				  - routeCountsBefore.informationFallback;
			const auto myProfileRouteRequested = (myProfileRouteCount == 1);
			const auto informationFallbackRequested
				= (informationFallbackCount == 1);
			const auto myAccountShown = [&](const auto &counts) {
				return (counts.mainSettings == 1)
					   && (counts.mainInformation == 1)
					   && (counts.mainSectionVisible == 1)
					   && (counts.mainSectionAnimating == 0)
					   && ShownInfoSectionMatches(
						   controller, [](const Info::Section &section) {
							   return (section.type()
									   == Info::Section::Type::Settings)
									  && (section.settingsType()
										  == Settings::InformationId());
						   });
			};
			const auto
				myProfileStateRestored = WaitForSettingsDeepLinkCondition([&] {
					return !storiesSupported
						   && controller->content()->isMainSectionShown()
						   && myAccountShown(
							   controller->content()
								   ->sectionStackCountsForRegressionTest())
						   && !ShownStoriesSection(controller)
						   && !controller->isLayerShown()
						   && (controller
								   ->featureUnavailableOnServerToastCallsForRegressionTest()
							   == toastBefore);
				});
			const auto stackCountsAtDeadline
				= controller->content()->sectionStackCountsForRegressionTest();
			const auto mainSectionShown
				= controller->content()->isMainSectionShown();
			const auto myAccountIsShown = myAccountShown(stackCountsAtDeadline);
			const auto storiesShown = ShownStoriesSection(controller);
			const auto layerHidden = !controller->isLayerShown();
			const auto toastUnchanged
				= (controller
					   ->featureUnavailableOnServerToastCallsForRegressionTest()
				   == toastBefore);
			if (storiesSupported || !myProfileStateRestored
				|| !myProfileRouteRequested || !informationFallbackRequested
				|| !mainSectionShown || !myAccountIsShown || storiesShown
				|| !layerHidden || !toastUnchanged) {
				const auto targetInfoCounts
					= CountSettingsDeepLinkInfoSections(controller);
				const auto stockInfoCounts
					= CountSettingsDeepLinkInfoSections(stockController);
				const auto targetWindowVisible
					= controller->widget()->isVisible();
				const auto targetWindowActive
					= (app.activeWindow() == &controller->window());
				const auto restoreConditionsMissing
					= int(!mainSectionShown) + int(!myAccountIsShown)
					  + int(storiesShown) + int(!layerHidden)
					  + int(!toastUnchanged);
				std::fprintf(
					stderr,
					"Settings deep link route and stack counts: "
					"my-profile-route=%d information-fallback=%d "
					"navigation-depth=%d navigation-top-history=%d "
					"navigation-top-section=%d navigation-top-info=%d "
					"navigation-top-settings=%d "
					"navigation-top-information=%d navigation-top-stories=%d "
					"main-history=%d main-other=%d main-info=%d "
					"main-section-visible=%d main-section-animating=%d "
					"main-settings=%d main-information=%d main-stories=%d "
					"restore-conditions-missing=%d.\n",
					myProfileRouteCount, informationFallbackCount,
					stackCountsAtDeadline.navigationDepth,
					stackCountsAtDeadline.navigationTopHistory,
					stackCountsAtDeadline.navigationTopSection,
					stackCountsAtDeadline.navigationTopInfo,
					stackCountsAtDeadline.navigationTopSettings,
					stackCountsAtDeadline.navigationTopInformation,
					stackCountsAtDeadline.navigationTopStories,
					stackCountsAtDeadline.mainHistory,
					stackCountsAtDeadline.mainOther,
					stackCountsAtDeadline.mainInfo,
					stackCountsAtDeadline.mainSectionVisible,
					stackCountsAtDeadline.mainSectionAnimating,
					stackCountsAtDeadline.mainSettings,
					stackCountsAtDeadline.mainInformation,
					stackCountsAtDeadline.mainStories,
					restoreConditionsMissing);
				std::fprintf(
					stderr,
					"Settings deep link my-profile observer counts: "
					"target-window-visible=%d target-window-active=%d "
					"target-wraps=%d target-visible-wraps=%d "
					"target-not-hidden-wraps=%d target-settings-wraps=%d "
					"target-information-wraps=%d "
					"target-information-visible=%d "
					"target-information-not-hidden=%d "
					"target-stories-wraps=%d stock-wraps=%d "
					"stock-information-wraps=%d stock-information-visible=%d "
					"stock-information-not-hidden=%d.\n",
					targetWindowVisible, targetWindowActive,
					targetInfoCounts.wraps, targetInfoCounts.visibleWraps,
					targetInfoCounts.notHiddenWraps,
					targetInfoCounts.settingsWraps,
					targetInfoCounts.informationWraps,
					targetInfoCounts.visibleInformationWraps,
					targetInfoCounts.notHiddenInformationWraps,
					targetInfoCounts.storiesWraps, stockInfoCounts.wraps,
					stockInfoCounts.informationWraps,
					stockInfoCounts.visibleInformationWraps,
					stockInfoCounts.notHiddenInformationWraps);
				std::fprintf(stderr,
							 "Settings deep link my-profile counts: "
							 "stories-supported=%d "
							 "state-restored=%d main-section=%d my-account=%d "
							 "stories=%d "
							 "layer-hidden=%d toast-unchanged=%d "
							 "expected=0/1/1/1/0/1/1.\n",
							 storiesSupported, myProfileStateRestored,
							 mainSectionShown, myAccountIsShown, storiesShown,
							 layerHidden, toastUnchanged);
				std::fprintf(
					stderr,
					"Settings deep link regression failed: my-profile did not "
					"open My Account on an unsupported session.\n");
				return false;
			}
			resetController(controller);
			QCoreApplication::processEvents();
		}
	}

	const auto stockWindowActivated
		= ActivateWindowForRegression(app, &stockController->window(), true);
	const auto stockFocusRestoreCheckAvailable
		= (stockWindowActivated
		   == WindowActivationForRegressionResult::Activated);
	const auto activeWindowRestored
		= (app.activeWindow() == &stockController->window());
	const auto activePrimaryWindowRestored
		= (app.activePrimaryWindow() == &stockController->window());
	if (activationFailed(stockWindowActivated)
		|| (stockFocusRestoreCheckAvailable
			&& (!activeWindowRestored || !activePrimaryWindowRestored))) {
		std::fprintf(stderr,
					 "Settings deep link activation counts: active-window=%d "
					 "active-primary-window=%d focus-check=%d expected=1/1.\n",
					 activeWindowRestored, activePrimaryWindowRestored,
					 stockFocusRestoreCheckAvailable);
		std::fprintf(
			stderr,
			"Settings deep link regression failed: stock window did not "
			"become active before missing-target checks.\n");
		return false;
	}
	resetController(stockController);
	QCoreApplication::processEvents();
	const auto missingTargetContext
		= QVariant::fromValue(ClickHandlerContext{});
	for (const auto &url : routes) {
		auto focusCheckAvailable = stockFocusRestoreCheckAvailable;
		if (focusCheckAvailable) {
			const auto activation = ActivateWindowForRegression(
				app, &stockController->window(), true);
			if (activationFailed(activation)) {
				std::fprintf(stderr, "Settings deep link regression failed: "
									 "stock window activation failed before "
									 "missing-target check.\n");
				return false;
			}
			focusCheckAvailable
				= (activation
				   == WindowActivationForRegressionResult::Activated);
		}
		if (focusCheckAvailable) {
			auto stableSince = QElapsedTimer();
			auto lastActivation = QElapsedTimer();
			const auto stable = WaitForRegressionCondition(
				[&] {
					if ((app.activeWindow() != &stockController->window())
						|| (app.activePrimaryWindow()
							!= &stockController->window())) {
						stableSince.invalidate();
						if (!lastActivation.isValid()
							|| (lastActivation.elapsed() >= 100)) {
							stockController->window().activate();
							lastActivation.start();
						}
						return false;
					}
					if (!stableSince.isValid()) {
						stableSince.start();
					}
					return stableSince.elapsed() >= 100;
				},
				1500);
			if (!stable && !Platform::IsApplicationActiveForRegression()) {
				focusCheckAvailable = false;
			} else if (!stable) {
				std::fprintf(stderr,
							 "Settings deep link regression failed: "
							 "stock window activation did not settle.\n");
				return false;
			}
		}
		const auto stockToastBeforeMissingController
			= stockController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto pinnedToastBeforeMissingController
			= pinnedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto blockedToastBeforeMissingController
			= blockedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto activeBeforeMissingController = app.activeWindow();
		const auto handled = app.openLocalUrl(url, missingTargetContext);
		QCoreApplication::processEvents();
		const auto stockToastAfterMissingController
			= stockController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto pinnedToastAfterMissingController
			= pinnedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto blockedToastAfterMissingController
			= blockedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		const auto stockMainSectionShown
			= stockController->content()->isMainSectionShown();
		const auto pinnedMainSectionShown
			= pinnedController->content()->isMainSectionShown();
		const auto blockedMainSectionShown
			= blockedController->content()->isMainSectionShown();
		const auto stockLayerShown = stockController->isLayerShown();
		const auto pinnedLayerShown = pinnedController->isLayerShown();
		const auto blockedLayerShown = blockedController->isLayerShown();
		const auto activeWindowChanged
			= focusCheckAvailable
			  && (app.activeWindow() != activeBeforeMissingController);
		const auto unchanged = handled
							   && (stockToastAfterMissingController
								   == stockToastBeforeMissingController)
							   && (pinnedToastAfterMissingController
								   == pinnedToastBeforeMissingController)
							   && (blockedToastAfterMissingController
								   == blockedToastBeforeMissingController)
							   && !stockMainSectionShown
							   && !pinnedMainSectionShown
							   && !blockedMainSectionShown && !stockLayerShown
							   && !pinnedLayerShown && !blockedLayerShown
							   && !activeWindowChanged;
		if (!unchanged) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: missing target was "
				"not a no-op for route=%s handled=%d "
				"toast-delta=%d/%d/%d main-section=%d/%d/%d "
				"layer=%d/%d/%d active-window-changed=%d focus-check=%d "
				"restored-blocked=%d.\n",
				url.toUtf8().constData(), handled,
				stockToastAfterMissingController
					- stockToastBeforeMissingController,
				pinnedToastAfterMissingController
					- pinnedToastBeforeMissingController,
				blockedToastAfterMissingController
					- blockedToastBeforeMissingController,
				stockMainSectionShown, pinnedMainSectionShown,
				blockedMainSectionShown, stockLayerShown, pinnedLayerShown,
				blockedLayerShown, activeWindowChanged, focusCheckAvailable,
				restoredBlockedWithoutPin);
			return false;
		}
	}

	pinnedController->window().activate();
	QCoreApplication::processEvents();
	const auto stockWindow = stockController->widget();
	const auto stockPreviousSize = stockWindow->size();
	const auto minimumLayerWidth = Info::LayerWidget::MinimalSupportedWidth();
	const auto restoreStockSize = gsl::finally([=] {
		stockWindow->resize(stockPreviousSize);
		QCoreApplication::processEvents();
	});
	stockWindow->resize(minimumLayerWidth - 1, stockPreviousSize.height());
	QCoreApplication::processEvents();
	if (stockWindow->width() >= minimumLayerWidth) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: could not constrain stock "
			"test window below Info layer width: width=%d minimum=%d.\n",
			stockWindow->width(), minimumLayerWidth);
		return false;
	}
	const auto stockToastBefore
		= stockController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	const auto hasStockSettingsSection = [&](Settings::Type type) {
		const auto counts
			= stockController->content()->sectionStackCountsForRegressionTest();
		const auto infoCounts
			= CountSettingsDeepLinkInfoSections(stockController);
		return (counts.mainSettings == 1) && (counts.mainSectionVisible == 1)
			   && (infoCounts.settingsWraps == 1)
			   && (infoCounts.settingsType
				   == static_cast<const void *>(type.get()));
	};
	if (!app.openLocalUrl(u"tg://settings/premium"_q,
						  contextFor(stockController))) {
		std::fprintf(
			stderr, "Settings deep link regression failed: stock Premium route "
					"was not handled.\n");
		return false;
	}
	QCoreApplication::processEvents();
	const auto stockOpensPremium
		= stockController->content()->isMainSectionShown()
		  && !stockController->isLayerShown()
		  && (stockController
				  ->featureUnavailableOnServerToastCallsForRegressionTest()
			  == stockToastBefore)
		  && (app.activeWindow() == &stockController->window());
	if (!stockOpensPremium) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: stock Premium route did "
			"not retain its section and focus behavior.\n");
		return false;
	}
	stockController->clearSectionStack(
		Window::SectionShow(anim::type::instant, anim::activation::background));
	QCoreApplication::processEvents();
	auto stockMessageState
		= std::optional<std::pair<HistoryWidget *, ClickHandlerContext>>();
	const auto hasStockInfoSection = [&](Info::Section::Type type) {
		const auto counts
			= stockController->content()->sectionStackCountsForRegressionTest();
		auto infoSectionCount = 0;
		auto matchingInfoSection = false;
		const auto widgets
			= stockController->content()->findChildren<QWidget *>();
		for (const auto widget : widgets) {
			const auto section = dynamic_cast<Info::SectionWidget *>(widget);
			if (!section) {
				continue;
			}
			++infoSectionCount;
			matchingInfoSection
				= (section->contentSectionForRegressionTest().type() == type);
		}
		return (counts.mainInfo == 1) && (counts.mainSectionVisible == 1)
			   && !stockController->isLayerShown() && (infoSectionCount == 1)
			   && matchingInfoSection;
	};
	const auto hasStockStarRefJoin = [&] {
		const auto counts
			= stockController->content()->sectionStackCountsForRegressionTest();
		auto infoSectionCount = 0;
		auto starRefJoinCount = 0;
		const auto widgets
			= stockController->content()->findChildren<QWidget *>();
		for (const auto widget : widgets) {
			const auto section = dynamic_cast<Info::SectionWidget *>(widget);
			if (!section) {
				continue;
			}
			++infoSectionCount;
			if (section->contentSectionForRegressionTest().type()
				!= Info::Section::Type::BotStarRef) {
				continue;
			}
			const auto children = section->findChildren<QWidget *>();
			for (const auto child : children) {
				const auto wrap = dynamic_cast<Info::WrapWidget *>(child);
				if (wrap
					&& (wrap->controller()->section().type()
						== Info::Section::Type::BotStarRef)
					&& (wrap->controller()->starrefType()
						== Info::BotStarRef::Type::Join)) {
					++starRefJoinCount;
				}
			}
		}
		return (counts.mainInfo == 1) && (counts.mainSectionVisible == 1)
			   && !stockController->isLayerShown() && (infoSectionCount == 1)
			   && (starRefJoinCount == 1);
	};
	const auto stockSavedMessagesHistoryShown = [&] {
		const auto historyWidget
			= stockController->content()->historyWidgetForRegressionTest();
		const auto counts
			= stockController->content()->sectionStackCountsForRegressionTest();
		return (counts.mainHistory == 1)
			   && !stockController->content()->isThirdSectionShown()
			   && (historyWidget == stockMessageState->first)
			   && (historyWidget->peer()
				   == stockController->session().user().get());
	};
	const auto noStockInfoSectionShown = [&] {
		return !ShownInfoSectionMatches(
			stockController, [](const Info::Section &) { return true; });
	};
	const auto stockCanJoinStarReferrals
		= stockController->session().appConfig().starrefJoinAllowed();
	struct ServerDependentStockMessageRoute {
		QString url;
		SettingsDeepLinkRouteForRegressionTest route;
	};
	auto stockRequestCapture = SettingsDeepLinkRequestCaptureForRegressionTest{
		.instance = &stockController->session().mtp(),
	};
	const auto serverDependentStockMessageRoutes = std::array{
		ServerDependentStockMessageRoute{
			u"tg://settings/stars/top-up"_q,
			SettingsDeepLinkRouteForRegressionTest::StarsTopUp,
		},
		ServerDependentStockMessageRoute{
			u"tg://settings/stars/gift"_q,
			SettingsDeepLinkRouteForRegressionTest::StarsGift,
		},
		ServerDependentStockMessageRoute{
			u"tg://settings/send-gift"_q,
			SettingsDeepLinkRouteForRegressionTest::SendGift,
		},
		ServerDependentStockMessageRoute{
			u"tg://settings/send-gift/self"_q,
			SettingsDeepLinkRouteForRegressionTest::SendGiftSelf,
		},
	};
	const auto findServerDependentStockMessageRoute = [&](const QString &url) {
		for (const auto &route : serverDependentStockMessageRoutes) {
			if (route.url == url) {
				return &route;
			}
		}
		return static_cast<const ServerDependentStockMessageRoute *>(nullptr);
	};
	const auto stockMessageRouteActionStarted
		= [&](const ServerDependentStockMessageRoute &route,
			  const SettingsDeepLinkRequestCountsForRegressionTest &before) {
			  const auto &after = stockRequestCapture.counts;
			  switch (route.route) {
			  case SettingsDeepLinkRouteForRegressionTest::StarsTopUp:
				  return after.starsTopupOptions > before.starsTopupOptions;
			  case SettingsDeepLinkRouteForRegressionTest::StarsGift:
				  return stockController->isLayerShown();
			  case SettingsDeepLinkRouteForRegressionTest::SendGift:
				  return (after.contactBirthdays > before.contactBirthdays)
						 || stockController->isLayerShown();
			  case SettingsDeepLinkRouteForRegressionTest::SendGiftSelf:
				  return (after.starGifts > before.starGifts)
						 || (after.savedStarGifts > before.savedStarGifts)
						 || stockController->isLayerShown();
			  case SettingsDeepLinkRouteForRegressionTest::MyProfile:
				  return false;
			  }
			  return false;
		  };
	const auto stockMessageRouteStateMatches =
		[&](const QString &url, bool routeDispatched, bool routeActionStarted) {
			if (findServerDependentStockMessageRoute(url)) {
				return routeDispatched && routeActionStarted
					   && stockSavedMessagesHistoryShown()
					   && noStockInfoSectionShown();
			}
			if (url == u"tg://settings/premium"_q) {
				return hasStockSettingsSection(Settings::PremiumId());
			} else if (url == u"tg://settings/stars"_q
					   || url == u"tg://settings/stars/topup"_q) {
				return hasStockSettingsSection(Settings::CreditsId());
			} else if (url == u"tg://settings/stars/stats"_q) {
				return hasStockInfoSection(Info::Section::Type::BotEarn);
			} else if (url == u"tg://settings/stars/earn"_q) {
				return stockCanJoinStarReferrals
						   ? hasStockStarRefJoin()
						   : (stockSavedMessagesHistoryShown()
							  && !stockController->isLayerShown()
							  && noStockInfoSectionShown());
			} else if (url == u"tg://settings/ton"_q) {
				return hasStockSettingsSection(Settings::CurrencyId());
			} else if (url == u"tg://settings/business"_q
					   || url == u"tg://settings/business/upgrade"_q) {
				return hasStockSettingsSection(Settings::BusinessId());
			} else if (url == u"tg://settings/business/do-not-hide-ads"_q) {
				return hasStockSettingsSection(Settings::BusinessId())
					   && (stockController->highlightControlId()
						   == u"business/sponsored"_q);
			}
			return false;
		};
	const auto previousStockHighlight = stockController->highlightControlId();
	const auto restoreStockHighlight = gsl::finally([&] {
		stockController->setHighlightControlId(previousStockHighlight);
	});
	auto stockBaseRestored = false;
	const auto restoreStockBase = [&] {
		resetController(stockController);
		const auto restored = WaitForRegressionCondition([&] {
			return !stockController->content()->isMainSectionShown()
				   && !stockController->content()->isThirdSectionShown()
				   && !stockController->isLayerShown()
				   && noStockInfoSectionShown();
		});
		if (!restored) {
			std::fprintf(
				stderr,
				"Settings deep link regression failed: stock window did not "
				"return to its base state after message routes.\n");
		}
		return restored;
	};
	const auto restoreStockBaseOnExit = gsl::finally([&] {
		if (!stockBaseRestored) {
			stockBaseRestored = restoreStockBase();
		}
	});
	const auto pinnedMessageState = prepareMessageLinkContext(pinnedController);
	if (!pinnedMessageState) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: could not prepare the "
			"custom Saved Messages click context.\n");
		return false;
	}
	const auto stockBeforeMessageMatrix
		= ActivateWindowForRegression(app, &stockController->window());
	if (activationFailed(stockBeforeMessageMatrix)) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: stock window did not "
			"activate before the custom message-link matrix.\n");
		return false;
	}
	const auto stockMessageFocusCheckAvailable
		= (stockBeforeMessageMatrix
		   == WindowActivationForRegressionResult::Activated);
	for (const auto &url : messageRoutes) {
		if (!clickMessageLink(
				url, pinnedController,
				not_null<HistoryWidget *>(pinnedMessageState->first),
				pinnedMessageState->second, &stockController->window(),
				stockMessageFocusCheckAvailable)) {
			return false;
		}
	}
	const auto pinnedBeforeMessageMatrix
		= ActivateWindowForRegression(app, &pinnedController->window());
	if (activationFailed(pinnedBeforeMessageMatrix)) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: custom window did not "
			"activate before its message-link matrix.\n");
		return false;
	}
	const auto pinnedMessageFocusCheckAvailable
		= (pinnedBeforeMessageMatrix
		   == WindowActivationForRegressionResult::Activated);
	for (const auto &url : messageRoutes) {
		if (!clickMessageLink(
				url, pinnedController,
				not_null<HistoryWidget *>(pinnedMessageState->first),
				pinnedMessageState->second, &pinnedController->window(),
				pinnedMessageFocusCheckAvailable)) {
			return false;
		}
	}
	resetController(stockController);
	resetController(pinnedController);
	resetController(blockedController);
	QCoreApplication::processEvents();
	{
		const auto previousAnimationsDisabled = anim::Disabled();
		anim::SetDisabled(true);
		const auto restoreAnimations = gsl::finally(
			[=] { anim::SetDisabled(previousAnimationsDisabled); });
		for (const auto &url : messageRoutes) {
			resetController(stockController);
			stockController->setHighlightControlId(QString());
			QCoreApplication::processEvents();
			const auto stockBeforeMessageRoute
				= activateSettingsWindow(&stockController->window());
			if (activationFailed(stockBeforeMessageRoute)) {
				std::fprintf(stderr,
							 "Settings deep link regression failed: stock "
							 "window did not "
							 "activate before message route=%s.\n",
							 url.toUtf8().constData());
				return false;
			}
			const auto stockFocusCheckAvailable
				= (stockBeforeMessageRoute
				   == WindowActivationForRegressionResult::Activated);
			stockMessageState = prepareMessageLinkContext(stockController);
			if (!stockMessageState
				|| stockMessageState->second.sessionWindow.get()
					   != stockController.get()) {
				std::fprintf(
					stderr,
					"Settings deep link regression failed: could not prepare "
					"the "
					"active stock Saved Messages click context for %s.\n",
					url.toUtf8().constData());
				return false;
			}
			const auto toastBefore
				= stockController
					  ->featureUnavailableOnServerToastCallsForRegressionTest();
			const auto routeDispatchesBefore
				= GetSettingsDeepLinkRouteCountsForRegressionTest(
					stockController.get());
			const auto infoCountsBefore
				= CountSettingsDeepLinkInfoSections(stockController);
			const auto handler = makeMessageLinkHandler(url);
			if (!handler) {
				std::fprintf(
					stderr,
					"Settings deep link regression failed: stock message link "
					"had no click handler for %s.\n",
					url.toUtf8().constData());
				return false;
			}
			const auto serverDependentRoute
				= findServerDependentStockMessageRoute(url);
			SettingsDeepLinkRequestCountsForRegressionTest requestCountsBefore;
			auto routeDispatched = false;
			auto routeActionStarted = !serverDependentRoute;
			auto routeStateMatched = false;
			{
				const auto previousRequestCapture
					= SetSettingsDeepLinkRequestCaptureForRegressionTest(
						&stockRequestCapture);
				const auto restoreRequestCapture = gsl::finally([=] {
					static_cast<void>(
						SetSettingsDeepLinkRequestCaptureForRegressionTest(
							previousRequestCapture));
				});
				requestCountsBefore = stockRequestCapture.counts;
				anim::SetDisabled(true);
				ActivateClickHandler(
					stockMessageState->first->window(), handler,
					ClickContext{
						Qt::LeftButton,
						QVariant::fromValue(stockMessageState->second),
					});
				const auto clickDispatchCompleted
					= WaitForMainQueueBarrierForRegressionTest()
					  == MainQueueBarrierResult::Completed;
				if (!clickDispatchCompleted) {
					std::fprintf(stderr,
								 "Settings deep link regression failed: stock "
								 "message click "
								 "dispatch did not complete for %s.\n",
								 url.toUtf8().constData());
					return false;
				}
			}
			routeDispatched = [&] {
				if (!serverDependentRoute) {
					return true;
				}
				const auto routeDispatchesAfter
					= GetSettingsDeepLinkRouteCountsForRegressionTest(
						stockController.get());
				const auto index
					= static_cast<std::size_t>(serverDependentRoute->route) - 1;
				return routeDispatchesAfter.messageRouteDispatches[index]
					   == routeDispatchesBefore.messageRouteDispatches[index]
							  + 1;
			}();
			routeStateMatched = WaitForRegressionCondition([&] {
				if (!anim::Disabled()) {
					anim::SetDisabled(true);
				}
				if (serverDependentRoute) {
					routeActionStarted = stockMessageRouteActionStarted(
						*serverDependentRoute, requestCountsBefore);
				}
				return stockMessageRouteStateMatches(url, routeDispatched,
													 routeActionStarted);
			});
			const auto toastUnchanged
				= stockController
					  ->featureUnavailableOnServerToastCallsForRegressionTest()
				  == toastBefore;
			const auto otherWindowsUnchanged
				= !pinnedController->content()->isMainSectionShown()
				  && !pinnedController->isLayerShown()
				  && !blockedController->content()->isMainSectionShown()
				  && !blockedController->isLayerShown();
			const auto stockWindowActive
				= !stockFocusCheckAvailable
				  || (app.activeWindow() == &stockController->window());
			if (!routeStateMatched || !toastUnchanged || !otherWindowsUnchanged
				|| !stockWindowActive) {
				const auto infoCounts
					= CountSettingsDeepLinkInfoSections(stockController);
				const auto sectionCounts
					= stockController->content()
						  ->sectionStackCountsForRegressionTest();
				std::fprintf(
					stderr,
					"Settings deep link regression failed: stock message "
					"route=%s "
					"route-state=%d route-dispatched=%d route-action=%d "
					"requests=%d/%d/%d/%d "
					"toast-unchanged=%d "
					"other-windows-unchanged=%d "
					"active-window=%d info-wraps=%d visible-wraps=%d "
					"not-hidden-wraps=%d settings-wraps=%d settings-wrap=%p "
					"settingsType=%p premiumType=%p "
					"before-settings-wrap=%p before-settingsType=%p "
					"main-info=%d main-settings=%d main-visible=%d "
					"main-animating=%d window-animating=%d "
					"animations-disabled=%d slow-multiplier=%d history=%d "
					"stories-wraps=%d.\n",
					url.toUtf8().constData(), routeStateMatched,
					routeDispatched, routeActionStarted,
					stockRequestCapture.counts.starsTopupOptions
						- requestCountsBefore.starsTopupOptions,
					stockRequestCapture.counts.contactBirthdays
						- requestCountsBefore.contactBirthdays,
					stockRequestCapture.counts.starGifts
						- requestCountsBefore.starGifts,
					stockRequestCapture.counts.savedStarGifts
						- requestCountsBefore.savedStarGifts,
					toastUnchanged, otherWindowsUnchanged, stockWindowActive,
					infoCounts.wraps, infoCounts.visibleWraps,
					infoCounts.notHiddenWraps, infoCounts.settingsWraps,
					infoCounts.settingsWrap, infoCounts.settingsType,
					static_cast<const void *>(Settings::PremiumId().get()),
					infoCountsBefore.settingsWrap,
					infoCountsBefore.settingsType, sectionCounts.mainInfo,
					sectionCounts.mainSettings,
					sectionCounts.mainSectionVisible,
					sectionCounts.mainSectionAnimating,
					stockController->content()->animatingShow(),
					anim::Disabled(), anim::SlowMultiplier(),
					sectionCounts.mainHistory, infoCounts.storiesWraps);
				return false;
			}
		}
	}
	stockBaseRestored = restoreStockBase();
	stockController->setHighlightControlId(previousStockHighlight);
	if (!stockBaseRestored) {
		return false;
	}
	resetController(stockController);
	QCoreApplication::processEvents();
	std::fprintf(stderr,
				 "Settings deep link regression passed: paid and story routes "
				 "refused in custom and blocked sessions; my-profile opened My "
				 "Account there; stock Premium and ordinary Settings routes "
				 "opened.\n");
	return true;
}

[[nodiscard]] HistoryItem *
AddPaidInvoiceRegressionMessage(not_null<Main::Session *> session, MsgId id,
								MsgId receiptMsgId) {
	using MediaFlag = MTPDmessageMediaInvoice::Flag;
	const auto media = MTP_messageMediaInvoice(
		MTP_flags(receiptMsgId ? MediaFlag::f_receipt_msg_id : MediaFlag()),
		MTP_string(u"Regression invoice"_q), MTP_string(u"Paid item"_q),
		MTPWebDocument(), MTP_int(int(receiptMsgId.bare)), MTP_string(u"USD"_q),
		MTP_long(100), MTP_string(u"regression"_q), MTPMessageExtendedMedia());
	const auto data = MTP_message(
		MTP_flags(MTPDmessage::Flag::f_from_id | MTPDmessage::Flag::f_media),
		MTP_int(int(id.bare)), peerToMTP(session->userPeerId()),
		MTPint(),	 // from_boosts_applied
		MTPstring(), // from_rank
		peerToMTP(session->userPeerId()),
		MTPPeer(), // saved_peer_id
		MTPMessageFwdHeader(),
		MTP_long(0), // via_bot_id
		MTPlong(),	 // via_business_bot_id
		MTPPeer(),	 // guestchat_via_from
		MTPMessageReplyHeader(),
		MTP_int(1), // date
		MTP_string(QString()), media, MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>(),
		MTP_int(0), // views
		MTP_int(0), // forwards
		MTPMessageReplies(),
		MTP_int(0), // edit_date
		MTPstring(), MTPlong(), MTPMessageReactions(),
		MTPVector<MTPRestrictionReason>(),
		MTP_int(0), // ttl_period
		MTPint(),	// quick_reply_shortcut_id
		MTPlong(),	// effect
		MTPFactCheck(),
		MTPint(),  // report_delivery_until_date
		MTPlong(), // paid_message_stars
		MTPSuggestedPost(),
		MTPint(),	 // schedule_repeat_period
		MTPstring(), // summary_from_language
		MTPRichMessage());
	const auto item = session->data().addNewMessage(data, MessageFlags(),
													NewMessageType::Existing);
	const auto invoice
		= (item && item->media()) ? item->media()->invoice() : nullptr;
	return (invoice && (invoice->receiptMsgId == receiptMsgId)) ? item
																: nullptr;
}

[[nodiscard]] bool RunPaidLinkRefusalRegression(
	Core::Application &app,
	not_null<Window::SessionController *> stockController,
	not_null<Window::SessionController *> pinnedController,
	not_null<Window::SessionController *> blockedController) {
	const auto configured
		= stockController->session().paidFeaturesSupported()
		  && !pinnedController->session().paidFeaturesSupported()
		  && !blockedController->session().paidFeaturesSupported()
		  && pinnedController->session().mtp().dcOptions().hasCustomServer()
		  && blockedController->session().mtp().dcOptions().blocked();
	if (!configured) {
		std::fprintf(
			stderr,
			"Paid link regression failed: session fixtures did not match "
			"stock, custom, and blocked accounts.\n");
		return false;
	}
	const auto controllers = std::vector<not_null<Window::SessionController *>>{
		stockController,
		pinnedController,
		blockedController,
	};
	const auto resetControllers = [&] {
		for (const auto &controller : controllers) {
			if (controller->isLayerShown()) {
				controller->hideLayer(anim::type::instant);
			}
			controller->clearSectionStack(Window::SectionShow(
				anim::type::instant, anim::activation::background));
		}
		QCoreApplication::processEvents();
	};
	const auto previousWindow = app.activeWindow();
	const auto restoreWindows = gsl::finally([&] {
		resetControllers();
		if (previousWindow) {
			previousWindow->activate();
		}
	});
	resetControllers();

	const auto local = std::vector<QString>{
		u"tg://invoice?slug=regression"_q,
		u"tg://premium_offer"_q,
		u"tg://premium_offer?ref=regression"_q,
		u"tg://premium_multigift?ref=regression"_q,
		u"tg://stars_topup?balance=10&purpose=regression"_q,
		u"tg://nft?slug=regression-1"_q,
		u"tg://stargift_auction?slug=regression"_q,
		u"tg://stars"_q,
		u"tg://ton"_q,
		u"tg://grams"_q,
		Core::TryConvertUrlToLocal(u"https://t.me/$regression"_q),
		Core::TryConvertUrlToLocal(u"https://t.me/invoice/regression"_q),
		Core::TryConvertUrlToLocal(u"https://t.me/nft/regression-1"_q),
		Core::TryConvertUrlToLocal(u"https://t.me/auction/regression"_q),
	};
	const auto internal = std::vector<QString>{
		u"internal:edit_paid_messages_fee/"_q
			+ QString::number(pinnedController->session().userPeerId().value),
		u"internal:stars_examples"_q,
	};
	for (const auto &url : local) {
		if (!url.startsWith(u"tg://"_q)) {
			std::fprintf(
				stderr,
				"Paid link regression failed: t.me link was not converted to "
				"a local link: %s.\n",
				url.toUtf8().constData());
			return false;
		}
	}
	const auto toastCounts = [&] {
		auto result = std::vector<int>();
		for (const auto &controller : controllers) {
			result.push_back(
				controller
					->featureUnavailableOnServerToastCallsForRegressionTest());
		}
		return result;
	};
	const auto paidUiOpen = [&] {
		return std::any_of(
			controllers.begin(), controllers.end(), [](const auto &controller) {
				return controller->content()->isMainSectionShown()
					   || controller->isLayerShown();
			});
	};
	const auto open = [&](const QString &url, const QVariant &context) {
		return url.startsWith(u"internal:"_q)
				   ? app.openInternalUrl(url, context)
				   : app.openLocalUrl(url, context);
	};
	const auto dispatchRefused = [&](const QString &url,
									 Window::SessionController *target) {
		const auto activeBefore = app.activeWindow();
		auto expected = toastCounts();
		for (auto i = 0; i != int(controllers.size()); ++i) {
			expected[i] += (controllers[i].get() == target) ? 1 : 0;
		}
		const auto context = target
								 ? QVariant::fromValue(ClickHandlerContext{
									   .sessionWindow = base::make_weak(target),
								   })
								 : QVariant::fromValue(ClickHandlerContext{});
		const auto handled = open(url, context);
		QCoreApplication::processEvents();
		const auto refused = handled && (toastCounts() == expected)
							 && !paidUiOpen()
							 && (app.activeWindow() == activeBefore);
		if (!refused) {
			std::fprintf(
				stderr,
				"Paid link regression failed: link=%s target=%p handled=%d "
				"toast-only=%d paid-ui-open=%d.\n",
				url.toUtf8().constData(), static_cast<void *>(target), handled,
				toastCounts() == expected, paidUiOpen());
		}
		resetControllers();
		return refused;
	};
	const auto stockWindow = &stockController->window();
	stockWindow->activate();
	QCoreApplication::processEvents();
	if ((app.activeWindow() != stockWindow) && !WaitForRegressionCondition([&] {
			return app.activeWindow() == stockWindow;
		})) {
		std::fprintf(
			stderr,
			"Paid link regression failed: stock window did not activate.\n");
		return false;
	}
	const auto dispatchMatrix = [&](Window::SessionController *target) {
		for (const auto &url : local) {
			if (!dispatchRefused(url, target)) {
				return false;
			}
		}
		for (const auto &url : internal) {
			if (!dispatchRefused(url, target)) {
				return false;
			}
		}
		return true;
	};
	if (!dispatchMatrix(pinnedController) || !dispatchMatrix(blockedController)
		|| !dispatchMatrix(nullptr)) {
		return false;
	}

	const auto checkoutRefused = [&](not_null<Window::SessionController *>
										 target) {
		const auto session = &target->session();
		const auto user = session->user();
		const auto results
			= std::make_shared<std::vector<Payments::CheckoutResult>>();
		const auto reactivate = [=](Payments::CheckoutResult result) {
			results->push_back(result);
		};
		const auto invoiceItem
			= AddPaidInvoiceRegressionMessage(session, MsgId(0x7e5701), 0);
		const auto receiptItem = AddPaidInvoiceRegressionMessage(
			session, MsgId(0x7e5702), MsgId(0x7e5703));
		if (!invoiceItem || !receiptItem) {
			std::fprintf(
				stderr,
				"Paid link regression failed: invoice message fixtures were "
				"not created in session %p.\n",
				static_cast<void *>(target.get()));
			return false;
		}
		auto payments = PaymentRequestCapture{
			.instance = &session->mtp(),
		};
		const auto restorePaymentCapture = gsl::finally(
			[previous = std::exchange(gPaymentRequestCapture, &payments)] {
				gPaymentRequestCapture = previous;
			});
		session->api()
			.request(MTPpayments_GetPaymentReceipt(MTP_inputPeerSelf(),
												   MTP_int(0x7e5703)))
			.send();
		const auto captureObserved
			= (payments.constructors
			   == std::vector<uint32>{mtpc_payments_getPaymentReceipt});
		payments.constructors.clear();
		const auto before = toastCounts();
		Payments::CheckoutProcess::Start(invoiceItem, Payments::Mode::Payment,
										 reactivate, nullptr);
		Payments::CheckoutProcess::Start(receiptItem, Payments::Mode::Receipt,
										 reactivate, nullptr);
		Payments::CheckoutProcess::Start(session, u"regression"_q, reactivate,
										 nullptr);
		Payments::CheckoutProcess::Start(
			Payments::InvoiceCredits{
				.session = session,
				.randomId = 0x7e57'0001ULL,
				.credits = 10,
				.currency = u"XTR"_q,
				.amount = 10,
			},
			reactivate);
		Payments::CheckoutProcess::Start(
			Payments::InvoiceStarGift{
				.giftId = 1,
				.randomId = 0x7e57'0002ULL,
				.recipient = user,
			},
			reactivate, nullptr);
		Payments::CheckoutProcess::Start(
			Payments::InvoicePremiumGiftCode{
				.purpose = Payments::InvoicePremiumGiftCodeUsers{
					.users = {user},
				},
				.currency = u"XTR"_q,
				.randomId = 0x7e57'0003ULL,
				.amount = 10,
				.storeQuantity = 1,
				.users = 1,
				.months = 3,
			},
			reactivate, nullptr);
		const auto starsFormDone
			= [=](Payments::CheckoutResult result, const MTPUpdates *) {
				  results->push_back(result);
			  };
		const auto savedGift = MTP_inputSavedStarGiftUser(MTP_int(0x7e5704));
		Ui::RequestStarsFormAndSubmit(
			target->uiShow(),
			MTP_inputInvoiceStarGiftUpgrade(
				MTP_flags(MTPDinputInvoiceStarGiftUpgrade::Flag()), savedGift),
			starsFormDone);
		Ui::RequestStarsFormAndSubmit(
			target->uiShow(),
			MTP_inputInvoiceStarGiftTransfer(savedGift, MTP_inputPeerSelf()),
			starsFormDone);
		const auto directInvoice
			= MTP_inputInvoiceStarGiftTransfer(savedGift, MTP_inputPeerSelf());
		Ui::SubmitStarsForm(target->uiShow(), directInvoice, 1, 1,
							starsFormDone);
		Ui::SubmitTonForm(target->uiShow(), directInvoice, 1,
						  CreditsAmount(1, 0, CreditsType::Ton), starsFormDone);
		const auto activeChatBefore = target->activeChatCurrent();
		const auto giftDocument
			= session->data().document(DocumentId(0x7e5707));
		const auto transferUnique
			= std::make_shared<Data::UniqueGift>(Data::UniqueGift{
				.slug = u"regression-1"_q,
				.model = Data::UniqueGiftModel{{}, giftDocument},
				.pattern = Data::UniqueGiftPattern{{}, giftDocument},
			});
		Ui::HandleDefaultGiftForRegressionTest(
			target, session->data().user(UserId(0x7e5705)),
			Info::PeerGifts::GiftTypeStars{
				.transferId = Data::SavedStarGiftId::User(MsgId(0x7e5704)),
				.info = Data::StarGift{
					.id = 0x7e5706,
					.unique = transferUnique,
					.document = giftDocument,
				},
				.mine = true,
			});
		QCoreApplication::processEvents();
		const auto callbacksSettled
			= WaitForRegressionCondition([&] { return results->size() >= 10; });
		auto expected = before;
		for (auto i = 0; i != int(controllers.size()); ++i) {
			expected[i] += (controllers[i] == target) ? 11 : 0;
		}
		const auto refused
			= callbacksSettled
			  && (*results
				  == std::vector<Payments::CheckoutResult>(
					  10, Payments::CheckoutResult::Cancelled))
			  && captureObserved && payments.constructors.empty()
			  && (target->activeChatCurrent() == activeChatBefore)
			  && (toastCounts() == expected) && !paidUiOpen();
		if (!refused) {
			std::fprintf(
				stderr,
				"Paid link regression failed: checkout start was not refused "
				"in session %p: results=%d toast-only=%d capture=%d "
				"payment-requests=%d.\n",
				static_cast<void *>(target.get()), int(results->size()),
				toastCounts() == expected, captureObserved,
				int(payments.constructors.size()));
		}
		resetControllers();
		return refused;
	};
	if (!checkoutRefused(pinnedController)
		|| !checkoutRefused(blockedController)) {
		return false;
	}

	const auto stockSettingsOpened = [&](Settings::Type type) {
		const auto main
			= stockController->content()->sectionStackCountsForRegressionTest();
		const auto mainSettingsShown
			= !stockController->isLayerShown()
			  && stockController->content()->isMainSectionShown()
			  && ((type == Settings::CreditsId()) ? main.mainCredits
												  : main.mainCurrency);
		const auto layer = dynamic_cast<Info::WrapWidget *>(
			stockController->activeLayerSection());
		const auto layerSettingsShown
			= stockController->isLayerShown() && layer
			  && (layer->controller()->section().type()
				  == Info::Section::Type::Settings)
			  && (layer->controller()->section().settingsType() == type);
		return mainSettingsShown || layerSettingsShown;
	};
	const auto stockOpens = [&](const QString &url, Settings::Type setting) {
		pinnedController->window().activate();
		QCoreApplication::processEvents();
		const auto before = toastCounts();
		const auto handled = open(
			url, QVariant::fromValue(ClickHandlerContext{
					 .sessionWindow = base::make_weak(stockController.get()),
				 }));
		const auto stockUiOpened
			= handled && WaitForRegressionCondition([&] {
				  return setting ? stockSettingsOpened(setting)
								 : stockController->isLayerShown();
			  });
		const auto toastUnchanged = (toastCounts() == before);
		const auto pinnedUiUnchanged
			= !pinnedController->content()->isMainSectionShown()
			  && !pinnedController->isLayerShown();
		const auto stockSectionShown
			= stockController->content()->isMainSectionShown();
		const auto stockLayerShown = stockController->isLayerShown();
		const auto expectedSettingsShown
			= setting && stockSettingsOpened(setting);
		const auto opened
			= stockUiOpened && toastUnchanged && pinnedUiUnchanged;
		if (!opened) {
			std::fprintf(
				stderr,
				"Paid link regression failed: stock link=%s did not keep its "
				"behavior: handled=%d stock-ui-opened=%d stock-section=%d "
				"stock-layer=%d expected-settings=%d toast-unchanged=%d "
				"pinned-ui-unchanged=%d.\n",
				url.toUtf8().constData(), handled, stockUiOpened,
				stockSectionShown, stockLayerShown, expectedSettingsShown,
				toastUnchanged, pinnedUiUnchanged);
		}
		resetControllers();
		return opened;
	};
	if (!stockOpens(u"tg://stars"_q, Settings::CreditsId())
		|| !stockOpens(u"tg://ton"_q, Settings::CurrencyId())
		|| !stockOpens(u"internal:stars_examples"_q, nullptr)) {
		return false;
	}
	std::fprintf(
		stderr,
		"Paid link regression passed: %d paid links refused in custom and "
		"blocked sessions and ignored without a target; message invoice, "
		"receipt, slug, Stars, gift, gift-code, gift upgrade and transfer, "
		"direct Stars and TON submit, and gift-list transfer starts refused "
		"before payment requests; stock links opened.\n",
		int(local.size() + internal.size()));
	return true;
}

[[nodiscard]] bool RunPassportLinkRefusalRegression(
	Core::Application &app, Main::Domain &domain,
	not_null<Main::Account *> stock, not_null<Main::Account *> pinned,
	not_null<Main::Account *> blank, not_null<Window::Controller *> stockWindow,
	not_null<Window::Controller *> pinnedWindow,
	not_null<Window::Controller *> blankWindow) {
	const auto stockController = stockWindow->sessionController();
	const auto pinnedController = pinnedWindow->sessionController();
	const auto blankController = blankWindow->sessionController();
	if (!stockController || !pinnedController || !blankController) {
		std::fprintf(
			stderr,
			"Passport link regression: a session controller is missing.\n");
		return false;
	}
	if (!stock->session().passportSupported()
		|| pinned->session().passportSupported()
		|| blank->session().passportSupported()
		|| pinned->mtp().dcOptions().blocked()
		|| !pinned->mtp().dcOptions().hasCustomServer()
		|| !blank->mtp().dcOptions().blocked()
		|| blank->mtp().dcOptions().hasCustomServer()) {
		std::fprintf(
			stderr,
			"Passport link regression: fixture capabilities do not match "
			"stock, custom, and blocked sessions.\n");
		return false;
	}
	stockController->clearPassportForm();
	pinnedController->clearPassportForm();
	blankController->clearPassportForm();
	const auto activeBefore = &domain.active();
	const auto restore = gsl::finally([&] {
		stockController->clearPassportForm();
		pinnedController->clearPassportForm();
		blankController->clearPassportForm();
		domain.activate(activeBefore);
	});
	const auto orderedAccounts = domain.orderedAccounts();
	const auto indexForAccount = [&](not_null<Main::Account *> account) {
		for (auto i = 0; i != int(orderedAccounts.size()); ++i) {
			if (orderedAccounts[i].get() == account.get()) {
				return i + 1;
			}
		}
		return 0;
	};
	const auto stockIndex = indexForAccount(stock);
	const auto pinnedIndex = indexForAccount(pinned);
	const auto invalidAccountIndex = int(orderedAccounts.size()) + 1;
	if (!stockIndex || !pinnedIndex) {
		std::fprintf(
			stderr,
			"Passport link regression: account index fixture is incomplete.\n");
		return false;
	}
	const auto callback = u"&callback_url=https%3A%2F%2Fexample.com"_q;
	const auto passportUrl = [&](bool hasNonce) {
		return u"tg://passport?bot_id=1&scope=%7B%7D&public_key=x"_q
			   + (hasNonce ? u"&nonce=y"_q : QString()) + callback;
	};
	const auto resolveUrl = [&](bool hasNonce, int accountIndex) {
		return u"tg://resolve?domain=telegrampassport&bot_id=1&scope=%7B%7D"_q
			   + u"&public_key=x"_q + (hasNonce ? u"&nonce=y"_q : QString())
			   + callback
			   + (accountIndex ? u"&acc="_q + QString::number(accountIndex)
							   : QString());
	};
	const auto links = std::vector<QString>{
		passportUrl(true),
		resolveUrl(true, 0),
		passportUrl(false),
		resolveUrl(false, 0),
		resolveUrl(true, stockIndex),
		resolveUrl(false, invalidAccountIndex),
	};
	const auto queuedWithoutController = [&](const QString &url) {
		const auto command = url.mid(u"tg://"_q.size());
		const auto options = qthelp::RegExOption::CaseInsensitive;
		for (const auto &[expression, handler] : Core::LocalUrlHandlers()) {
			const auto match
				= qthelp::regex_match(expression, command, options);
			if (match) {
				return !handler(nullptr, match, {});
			}
		}
		return false;
	};
	for (const auto &url : links) {
		if (!queuedWithoutController(url)) {
			std::fprintf(
				stderr, "Passport link regression: missing controller consumed "
						"or missed a URL.\n");
			return false;
		}
	}
	const auto contextFor = [](Window::SessionController *controller) {
		return QVariant::fromValue(ClickHandlerContext{
			.sessionWindow = controller,
		});
	};
	const auto toastCalls = [](Window::SessionController *controller) {
		return controller
			->featureUnavailableOnServerToastCallsForRegressionTest();
	};
	const auto hasPassportForm = [](Window::SessionController *controller) {
		return controller->passportFormExistsForRegressionTest();
	};
	const auto refuse = [&](const char *label,
							Window::SessionController *controller,
							const QString &url) {
		const auto stockToastBefore = toastCalls(stockController);
		const auto pinnedToastBefore = toastCalls(pinnedController);
		const auto blankToastBefore = toastCalls(blankController);
		const auto handled = app.openLocalUrl(url, contextFor(controller));
		QCoreApplication::processEvents();
		const auto stockToastAfter = toastCalls(stockController);
		const auto pinnedToastAfter = toastCalls(pinnedController);
		const auto blankToastAfter = toastCalls(blankController);
		const auto refused
			= handled && !hasPassportForm(stockController)
			  && !hasPassportForm(pinnedController)
			  && !hasPassportForm(blankController)
			  && (stockToastAfter
				  == stockToastBefore + (controller == stockController))
			  && (pinnedToastAfter
				  == pinnedToastBefore + (controller == pinnedController))
			  && (blankToastAfter
				  == blankToastBefore + (controller == blankController));
		if (!refused) {
			std::fprintf(
				stderr,
				"Passport link regression: %s refusal mismatch for %s.\n",
				label, url.toUtf8().constData());
		}
		return refused;
	};
	domain.activate(stock);
	if (&domain.active() != stock.get()) {
		std::fprintf(
			stderr,
			"Passport link regression: stock account was not active.\n");
		return false;
	}
	for (const auto &url : links) {
		if (!refuse("custom", pinnedController, url)) {
			return false;
		}
	}
	domain.activate(pinned);
	if (&domain.active() != pinned.get()) {
		std::fprintf(
			stderr,
			"Passport link regression: custom account was not active.\n");
		return false;
	}
	for (const auto &url : std::vector<QString>{
			 passportUrl(true),
			 resolveUrl(true, 0),
			 resolveUrl(true, pinnedIndex),
			 resolveUrl(false, invalidAccountIndex),
		 }) {
		const auto toastBefore = toastCalls(stockController);
		const auto pinnedToastBefore = toastCalls(pinnedController);
		const auto blankToastBefore = toastCalls(blankController);
		const auto handled = app.openLocalUrl(url, contextFor(stockController));
		QCoreApplication::processEvents();
		const auto opened
			= handled && hasPassportForm(stockController)
			  && !hasPassportForm(pinnedController)
			  && !hasPassportForm(blankController)
			  && (toastCalls(stockController) == toastBefore)
			  && (toastCalls(pinnedController) == pinnedToastBefore)
			  && (toastCalls(blankController) == blankToastBefore);
		stockController->clearPassportForm();
		if (!opened) {
			std::fprintf(
				stderr,
				"Passport link regression: stock behavior changed for %s.\n",
				url.toUtf8().constData());
			return false;
		}
	}
	domain.activate(stock);
	if (&domain.active() != stock.get()) {
		std::fprintf(
			stderr,
			"Passport link regression: stock account was not active.\n");
		return false;
	}
	for (const auto &url : links) {
		if (!refuse("blocked-without-pin", blankController, url)) {
			return false;
		}
	}
	const auto restartToastBefore = toastCalls(pinnedController);
	pinnedController->showPassportForm(Passport::FormRequest(
		UserId(1), u"{}"_q, u"https://example.com"_q, u"x"_q, u"y"_q));
	if (hasPassportForm(pinnedController)
		|| (toastCalls(pinnedController) != restartToastBefore + 1)) {
		std::fprintf(
			stderr,
			"Passport link regression: restart bypassed the session gate.\n");
		return false;
	}
	std::fprintf(stderr,
				 "Passport link regression passed: URL variants followed their "
				 "owning stock, custom, and blocked sessions.\n");
	return true;
}

[[nodiscard]] int
AcceptedMiniAppOpens(not_null<Main::Session *> session,
					 not_null<UserData *> bot,
					 not_null<Window::SessionController *> controller) {
	const auto action = Api::SendAction(session->data().history(bot));
	const auto sources = std::vector<InlineBots::WebViewSource>{
		InlineBots::WebViewSource{InlineBots::WebViewSourceButton{}},
		InlineBots::WebViewSource{
			InlineBots::WebViewSourceButton{.simple = true}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceSwitch{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceLinkApp{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceLinkAttachMenu{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceLinkBotProfile{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceMainMenu{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceAttachMenu{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceBotMenu{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceGame{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceBotProfile{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceAgeVerification{}},
		InlineBots::WebViewSource{InlineBots::WebViewSourceJoinChat{}},
	};
	if (static_cast<int>(sources.size()) != kRegressionEntryClassCount) {
		return -1;
	}
	auto accepted = 0;
	for (const auto &source : sources) {
		if (session->attachWebView().open({
			.bot = bot,
			.context = {
				.controller = controller,
				.action = action,
				.maySkipConfirmation = true,
			},
			.source = source,
		})) {
			++accepted;
		}
	}
	return accepted;
}

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
[[nodiscard]] ChannelData *AddBoostRegressionChannel(Main::Session &session,
													 ChannelId id,
													 uint64 accessHash,
													 const QString &name,
													 const QString &username) {
	using Flag = MTPDchannel::Flag;
	const auto chat = MTP_channel(
		MTP_flags(Flag::f_broadcast | Flag::f_access_hash | Flag::f_username),
		MTP_long(id.bare), MTP_long(accessHash), MTP_string(name),
		MTP_string(username), MTP_chatPhotoEmpty(), MTP_int(1),
		MTPVector<MTPRestrictionReason>(), MTPChatAdminRights(),
		MTPChatBannedRights(), MTPChatBannedRights(), MTPint(),
		MTPVector<MTPUsername>(), MTPRecentStory(), MTPPeerColor(),
		MTPPeerColor(), MTPEmojiStatus(), MTPint(), MTPint(), MTPlong(),
		MTPlong(), MTPlong(), MTPlong());
	const auto peer = session.data().processChats(MTP_vector<MTPChat>({chat}));
	return peer ? peer->asChannel() : nullptr;
}

[[nodiscard]] bool RunBoostEntryPathRefusalRegression(
	Core::Application &app, not_null<Main::Account *> stock,
	not_null<Main::Account *> pinned, not_null<Main::Account *> blocked,
	not_null<Window::SessionController *> stockController,
	not_null<Window::SessionController *> pinnedController,
	not_null<Window::SessionController *> blockedController) {
	const auto activeAtStart = &app.domain().active();
	const auto restoreActive
		= gsl::finally([&] { app.domain().activate(activeAtStart); });
	const auto sameIdentity
		= stock->session().uniqueId() == pinned->session().uniqueId()
		  && stock->session().uniqueId() == blocked->session().uniqueId();
	const auto channelId = ChannelId(1251);
	const auto accessHash = uint64(125100);
	const auto username = u"regression_boost"_q;
	const auto stockChannel
		= AddBoostRegressionChannel(stock->session(), channelId, accessHash,
									u"Stock boost channel"_q, username);
	const auto pinnedChannel
		= AddBoostRegressionChannel(pinned->session(), channelId, accessHash,
									u"Pinned boost channel"_q, username);
	const auto blockedChannel
		= AddBoostRegressionChannel(blocked->session(), channelId, accessHash,
									u"Blocked boost channel"_q, username);
	if (!sameIdentity || !stockChannel || !pinnedChannel || !blockedChannel) {
		std::fprintf(
			stderr, "Boost entry regression failed: session or channel fixture "
					"was incomplete.\n");
		return false;
	}
	const auto pinnedBoostFlowsBefore
		= pinnedController->boostFlowsOpenedForRegressionTest();
	const auto blockedBoostFlowsBefore
		= blockedController->boostFlowsOpenedForRegressionTest();
	auto requests = BoostRequestCaptureForRegressionTest{
		.sessions = {
			{ .instance = &stock->session().mtp() },
			{ .instance = &pinned->session().mtp() },
			{ .instance = &blocked->session().mtp() },
		},
	};
	const auto previousCapture
		= SetBoostRequestCaptureForRegressionTest(&requests);
	const auto restoreCapture = gsl::finally([=] {
		static_cast<void>(
			SetBoostRequestCaptureForRegressionTest(previousCapture));
	});
	const auto countsFor = [&](const MTP::Instance *instance)
		-> const BoostRequestSessionCountsForRegressionTest & {
		const auto i = std::find_if(
			requests.sessions.begin(), requests.sessions.end(),
			[&](const auto &session) { return session.instance == instance; });
		return *i;
	};
	const auto noBoostRequestsFor = [&](const MTP::Instance *instance) {
		const auto &counts = countsFor(instance);
		return !counts.boostsStatus && !counts.myBoosts && !counts.applyBoost;
	};
	const auto openLink = [&](not_null<Window::SessionController *> controller,
							  const QString &link) {
		const auto context = QVariant::fromValue(ClickHandlerContext{
			.sessionWindow = base::make_weak(controller.get()),
		});
		return app.openLocalUrl(Core::TryConvertUrlToLocal(link), context);
	};
	const auto pinnedToastBefore
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	app.domain().activate(stock);
	const auto tmeBoostOpened
		= openLink(pinnedController, u"https://t.me/regression_boost?boost"_q);
	QCoreApplication::processEvents();
	const auto pinnedLinkOpenedFirst
		= tmeBoostOpened
		  && (pinnedController->activeChatCurrent().peer() == pinnedChannel)
		  && (pinnedController
				  ->featureUnavailableOnServerPeerForRegressionTest()
			  == pinnedChannel)
		  && (pinnedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest()
			  == pinnedToastBefore + 1);
	if (!pinnedLinkOpenedFirst || !noBoostRequestsFor(&pinned->session().mtp())
		|| !noBoostRequestsFor(&blocked->session().mtp())
		|| !noBoostRequestsFor(&stock->session().mtp())
		|| pinnedController->boostFlowsOpenedForRegressionTest()
			   != pinnedBoostFlowsBefore) {
		std::fprintf(stderr,
					 "Boost entry regression failed: custom t.me boost link "
					 "did not open the channel before the shared refusal.\n");
		return false;
	}
	const auto pinnedToastAfterLink
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	pinnedController->showPeerHistory(pinned->session().user());
	const auto pinnedHistoryRestored = WaitForRegressionCondition([&] {
		return pinnedController->activeChatCurrent().peer()
			   == pinned->session().user();
	});
	const auto normalPinnedLinkOpened
		= pinnedHistoryRestored
		  && openLink(pinnedController, u"https://t.me/regression_boost"_q);
	const auto normalPinnedChannelOpened
		= normalPinnedLinkOpened && WaitForRegressionCondition([&] {
			  return pinnedController->activeChatCurrent().peer()
					 == pinnedChannel;
		  });
	const auto normalPinnedToastUnchanged
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == pinnedToastAfterLink;
	const auto normalPinnedNoBoostRequests
		= noBoostRequestsFor(&pinned->session().mtp());
	if (!normalPinnedChannelOpened || !normalPinnedToastUnchanged
		|| !normalPinnedNoBoostRequests) {
		std::fprintf(
			stderr,
			"Boost entry regression failed: custom normal channel link "
			"opened=%d "
			"history_restored=%d channel_opened=%d toast_unchanged=%d "
			"requests=%d/%d/%d.\n",
			bool(normalPinnedLinkOpened), bool(pinnedHistoryRestored),
			bool(normalPinnedChannelOpened), bool(normalPinnedToastUnchanged),
			countsFor(&pinned->session().mtp()).boostsStatus,
			countsFor(&pinned->session().mtp()).myBoosts,
			countsFor(&pinned->session().mtp()).applyBoost);
		return false;
	}
	const auto pinnedToastBeforeSlowMode
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	pinnedController->resolveBoostState(pinnedChannel, 2);
	const auto pinnedSlowModeRefused
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == pinnedToastBeforeSlowMode + 1;
	const auto pinnedToastBeforeApply
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	pinnedController->applyBoostForRegressionTest(pinnedChannel);
	const auto pinnedApplyRefused
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == pinnedToastBeforeApply + 1;
	const auto pinnedToastBeforeApplyChecked
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	pinnedController->applyBoostsCheckedForRegressionTest(pinnedChannel);
	const auto pinnedApplyCheckedRefused
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == pinnedToastBeforeApplyChecked + 1;
	if (!pinnedSlowModeRefused || !pinnedApplyRefused
		|| !pinnedApplyCheckedRefused
		|| !noBoostRequestsFor(&pinned->session().mtp())
		|| pinnedController->boostFlowsOpenedForRegressionTest()
			   != pinnedBoostFlowsBefore) {
		std::fprintf(
			stderr, "Boost entry regression failed: custom direct or slow-mode "
					"boost path was not refused atomically.\n");
		return false;
	}

	const auto blockedToastBefore
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	app.domain().activate(stock);
	const auto blockedBoostOpened
		= openLink(blockedController, u"tg://boost?channel=1251"_q);
	QCoreApplication::processEvents();
	const auto blockedLinkOpenedFirst
		= blockedBoostOpened
		  && (blockedController->activeChatCurrent().peer() == blockedChannel)
		  && (blockedController
				  ->featureUnavailableOnServerPeerForRegressionTest()
			  == blockedChannel)
		  && (blockedController
				  ->featureUnavailableOnServerToastCallsForRegressionTest()
			  == blockedToastBefore + 1);
	if (!blockedLinkOpenedFirst
		|| !noBoostRequestsFor(&blocked->session().mtp())
		|| blockedController->boostFlowsOpenedForRegressionTest()
			   != blockedBoostFlowsBefore) {
		std::fprintf(stderr,
					 "Boost entry regression failed: blocked tg boost link "
					 "did not open the channel before the shared refusal.\n");
		return false;
	}
	const auto blockedToastAfterLink
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	blockedController->showPeerHistory(blocked->session().user());
	const auto blockedHistoryRestored = WaitForRegressionCondition([&] {
		return blockedController->activeChatCurrent().peer()
			   == blocked->session().user();
	});
	const auto normalBlockedLinkOpened
		= blockedHistoryRestored
		  && openLink(blockedController, u"https://t.me/regression_boost"_q);
	const auto normalBlockedChannelOpened
		= normalBlockedLinkOpened && WaitForRegressionCondition([&] {
			  return blockedController->activeChatCurrent().peer()
					 == blockedChannel;
		  });
	const auto normalBlockedToastUnchanged
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == blockedToastAfterLink;
	const auto normalBlockedNoBoostRequests
		= noBoostRequestsFor(&blocked->session().mtp());
	if (!normalBlockedChannelOpened || !normalBlockedToastUnchanged
		|| !normalBlockedNoBoostRequests) {
		std::fprintf(
			stderr,
			"Boost entry regression failed: blocked normal channel link "
			"opened=%d "
			"history_restored=%d channel_opened=%d toast_unchanged=%d "
			"requests=%d/%d/%d.\n",
			bool(normalBlockedLinkOpened), bool(blockedHistoryRestored),
			bool(normalBlockedChannelOpened), bool(normalBlockedToastUnchanged),
			countsFor(&blocked->session().mtp()).boostsStatus,
			countsFor(&blocked->session().mtp()).myBoosts,
			countsFor(&blocked->session().mtp()).applyBoost);
		return false;
	}
	const auto blockedToastBeforeSlowMode
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	blockedController->resolveBoostState(blockedChannel, 3);
	const auto blockedSlowModeRefused
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == blockedToastBeforeSlowMode + 1;
	const auto blockedToastBeforeApply
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	blockedController->applyBoostForRegressionTest(blockedChannel);
	const auto blockedApplyRefused
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == blockedToastBeforeApply + 1;
	const auto blockedToastBeforeApplyChecked
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	blockedController->applyBoostsCheckedForRegressionTest(blockedChannel);
	const auto blockedApplyCheckedRefused
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == blockedToastBeforeApplyChecked + 1;
	if (!blockedSlowModeRefused || !blockedApplyRefused
		|| !blockedApplyCheckedRefused
		|| !noBoostRequestsFor(&blocked->session().mtp())
		|| blockedController->boostFlowsOpenedForRegressionTest()
			   != blockedBoostFlowsBefore) {
		std::fprintf(
			stderr,
			"Boost entry regression failed: blocked direct or slow-mode "
			"boost path was not refused atomically.\n");
		return false;
	}

	const auto stockToastBefore
		= stockController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	stockController->showPeerHistory(stock->session().user());
	app.domain().activate(pinned);
	const auto stockBoostOpened
		= openLink(stockController, u"tg://boost?channel=1251"_q);
	const auto stockStatusKept
		= countsFor(&stock->session().mtp()).boostsStatus == 1;
	const auto stockToastKept
		= stockController
			  ->featureUnavailableOnServerToastCallsForRegressionTest()
		  == stockToastBefore;
	const auto stockNavigationKept = stockController->activeChatCurrent().peer()
									 == stock->session().user();
	stockController->applyBoostForRegressionTest(stockChannel);
	const auto stockApplicationKept
		= countsFor(&stock->session().mtp()).myBoosts == 1;
	stockController->applyBoostsCheckedForRegressionTest(stockChannel);
	const auto stockApplyKept
		= countsFor(&stock->session().mtp()).applyBoost == 1;
	if (!stockBoostOpened || !stockStatusKept || !stockToastKept
		|| !stockNavigationKept || !stockApplicationKept || !stockApplyKept
		|| !noBoostRequestsFor(&pinned->session().mtp())
		|| !noBoostRequestsFor(&blocked->session().mtp())) {
		std::fprintf(
			stderr,
			"Boost entry regression failed: stock boost behavior changed "
			"or the owning session was crossed.\n");
		return false;
	}

	const auto pinnedToastAtNoController
		= pinnedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	const auto stockToastAtNoController
		= stockController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	const auto blockedToastAtNoController
		= blockedController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	const auto stockRequestsAtNoController = countsFor(&stock->session().mtp());
	auto noControllerNoOp = false;
	for (const auto &handler : Core::LocalUrlHandlers()) {
		const auto match
			= qthelp::regex_match(handler.expression, u"boost?channel=1251"_q,
								  qthelp::RegExOption::CaseInsensitive);
		if (match) {
			noControllerNoOp = !handler.handler(nullptr, match, QVariant());
			break;
		}
	}
	if (!noControllerNoOp
		|| pinnedController
				   ->featureUnavailableOnServerToastCallsForRegressionTest()
			   != pinnedToastAtNoController
		|| stockController
				   ->featureUnavailableOnServerToastCallsForRegressionTest()
			   != stockToastAtNoController
		|| blockedController
				   ->featureUnavailableOnServerToastCallsForRegressionTest()
			   != blockedToastAtNoController
		|| countsFor(&stock->session().mtp()).boostsStatus
			   != stockRequestsAtNoController.boostsStatus
		|| countsFor(&stock->session().mtp()).myBoosts
			   != stockRequestsAtNoController.myBoosts
		|| countsFor(&stock->session().mtp()).applyBoost
			   != stockRequestsAtNoController.applyBoost
		|| !noBoostRequestsFor(&pinned->session().mtp())
		|| !noBoostRequestsFor(&blocked->session().mtp())) {
		std::fprintf(
			stderr, "Boost entry regression failed: missing controller context "
					"fell back to another window.\n");
		return false;
	}
	std::fprintf(
		stderr,
		"Boost entry regression passed: custom and blocked links opened the "
		"channel before refusal, unsupported sessions sent no boost requests, "
		"and stock behavior stayed on its owning session.\n");
	return true;
}
#endif

struct PeerMenuSnapshot final {
	QStringList actions;
	QStringList accessibleNames;
	QStringList keyboardNames;
};

[[nodiscard]] PeerMenuSnapshot SnapshotMenuActions(Ui::PopupMenu &menu) {
	auto result = PeerMenuSnapshot();
	for (const auto &action : menu.actions()) {
		if (action->isSeparator()) {
			continue;
		}
		const auto actionName = action->text().trimmed();
		result.actions.push_back(actionName);
		if (action->isEnabled()) {
			result.keyboardNames.push_back(actionName);
		}
		const auto item = menu.menu()->itemForAction(action);
		if (!item) {
			continue;
		}
		const auto accessible = QAccessible::queryAccessibleInterface(item);
		if (!accessible) {
			continue;
		}
		const auto accessibleName
			= accessible->text(QAccessible::Name).trimmed();
		if (!accessibleName.isEmpty()) {
			result.accessibleNames.push_back(accessibleName);
		}
	}
	return result;
}

[[nodiscard]] PeerMenuSnapshot
SnapshotPeerMenu(not_null<Window::SessionController *> controller,
				 Dialogs::Key key, Dialogs::EntryState::Section section) {
	auto menu = Ui::PopupMenu(nullptr);
	const auto addAction = Ui::Menu::CreateAddActionCallback(&menu);
	Window::FillDialogsEntryMenu(controller,
								 Dialogs::EntryState{
									 .key = key,
									 .section = section,
								 },
								 addAction);
	return SnapshotMenuActions(menu);
}

[[nodiscard]] PeerMenuSnapshot
SnapshotVideoChatMenu(not_null<Window::SessionController *> controller,
					  Dialogs::Key key) {
	auto menu = Ui::PopupMenu(nullptr);
	Window::FillVideoChatMenu(controller, {.key = key},
							  Ui::Menu::CreateAddActionCallback(&menu));
	return SnapshotMenuActions(menu);
}

[[nodiscard]] bool RunMessagesPrivacyBoxPassRegression(
	not_null<Window::SessionController *> controller, UserId selfId,
	bool supported, bool premium, const char *sessionName) {
	auto &session = controller->session();
	const auto wasPremium = session.premium();
	if (!SetRegressionSessionPremium(&session, selfId, premium)) {
		std::fprintf(stderr,
					 "Messages privacy regression failed: session=%s could "
					 "not set Premium=%d.\n",
					 sessionName, premium);
		return false;
	}
	const auto allowed = premium || session.appConfig().newRequirePremiumFree();
	const auto chargeAvailable = session.appConfig().paidMessagesAvailable();
	auto capture = ChannelSaveRequestCapture{
		.instance = &session.mtp(),
	};
	const auto restoreCapture = gsl::finally(
		[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
			gChannelSaveRequestCapture = previous;
		});
	if (controller->isLayerShown()) {
		controller->hideLayer(anim::type::instant);
	}
	auto box = controller->show(
		Box(EditMessagesPrivacyBox, controller.get(), QString()),
		Ui::LayerOption::KeepOther, anim::type::instant);
	QCoreApplication::processEvents();
	const auto content = box.get();
	const auto layer = content ? content->parentWidget() : nullptr;
	if (!layer) {
		std::fprintf(stderr,
					 "Messages privacy regression failed: session=%s "
					 "premium=%d box did not open.\n",
					 sessionName, premium);
		return false;
	}
	auto radios = QStringList();
	auto controls = QStringList();
	for (const auto widget : content->findChildren<QWidget *>()) {
		if (const auto radio = dynamic_cast<Ui::Radiobutton *>(widget)) {
			radios.push_back(radio->accessibilityName());
		} else if (const auto button
				   = dynamic_cast<Ui::SettingsButton *>(widget)) {
			controls.push_back(button->accessibilityName());
		}
	}
	const auto findButton = [&](const QString &text) {
		for (const auto widget : layer->findChildren<QWidget *>()) {
			const auto button = dynamic_cast<Ui::RoundButton *>(widget);
			if (button
				&& !button->accessibilityName().compare(text,
														Qt::CaseInsensitive)) {
				return button;
			}
		}
		return static_cast<Ui::RoundButton *>(nullptr);
	};
	const auto hasEverybody
		= radios.contains(tr::lng_messages_privacy_everyone(tr::now));
	const auto hasRestricted
		= radios.contains(tr::lng_messages_privacy_restricted(tr::now));
	const auto hasCharge
		= radios.contains(tr::lng_messages_privacy_charge(tr::now));
	const auto hasSubscribe
		= controls.contains(tr::lng_messages_privacy_premium_button(tr::now));
	const auto save = findButton(tr::lng_settings_save(tr::now));
	const auto done = findButton(tr::lng_about_done(tr::now));
	const auto expectSave = supported && allowed;
	const auto action = expectSave ? save : done;
	const auto optionsMatch
		= supported
			  ? (hasEverybody && hasRestricted && (hasCharge == chargeAvailable)
				 && (hasSubscribe == !allowed))
			  : ((radios.size() == 1) && hasEverybody && !hasRestricted
				 && !hasCharge && !hasSubscribe);
	const auto buttonsMatch = (!save == !expectSave) && (!done == expectSave);
	if (!optionsMatch || !buttonsMatch || !action) {
		std::fprintf(
			stderr,
			"Messages privacy regression failed: session=%s premium=%d "
			"radios=%d everybody=%d restricted=%d charge=%d subscribe=%d "
			"save=%d done=%d expected-paid=%d.\n",
			sessionName, premium, int(radios.size()), hasEverybody,
			hasRestricted, hasCharge, hasSubscribe, save != nullptr,
			done != nullptr, supported);
		return false;
	}
	action->clicked(Qt::KeyboardModifiers(), Qt::LeftButton);
	const auto closed = WaitForRegressionCondition([&] { return !box; });
	const auto privacyRequests = std::count_if(
		capture.requests.begin(), capture.requests.end(),
		[](const CapturedChannelSaveRequest &request) {
			return !request.body.isEmpty()
				   && (static_cast<uint32>(request.body.front())
					   == mtpc_account_setGlobalPrivacySettings);
		});
	const auto premiumRestored
		= SetRegressionSessionPremium(&session, selfId, wasPremium);
	if (!closed || (privacyRequests != (expectSave ? 1 : 0))
		|| !premiumRestored) {
		std::fprintf(
			stderr,
			"Messages privacy regression failed: session=%s premium=%d "
			"closed=%d setGlobalPrivacySettings=%d expected=%d "
			"premium-restored=%d.\n",
			sessionName, premium, closed, int(privacyRequests),
			expectSave ? 1 : 0, premiumRestored);
		return false;
	}
	return true;
}

[[nodiscard]] bool RunMessagesPrivacyBoxRegression(
	not_null<Window::SessionController *> controller, UserId selfId,
	bool supported, const char *sessionName) {
	if (controller->session().paidFeaturesSupported() != supported) {
		std::fprintf(stderr,
					 "Messages privacy regression failed: session=%s "
					 "capability=%d expected=%d.\n",
					 sessionName, controller->session().paidFeaturesSupported(),
					 supported);
		return false;
	}
	return RunMessagesPrivacyBoxPassRegression(controller, selfId, supported,
											   true, sessionName)
		   && RunMessagesPrivacyBoxPassRegression(controller, selfId, supported,
												  false, sessionName);
}

[[nodiscard]] bool RunBoostMenuVisibilityRegression(
	not_null<Window::SessionController *> controller, bool supported,
	const char *sessionName) {
	auto &session = controller->session();
	if (session.paidFeaturesSupported() != supported) {
		std::fprintf(stderr,
					 "Boost menu regression failed: session=%s capability=%d "
					 "expected=%d.\n",
					 sessionName, session.paidFeaturesSupported(), supported);
		return false;
	}
	const auto configureChannel
		= [](not_null<ChannelData *> channel, const QString &name,
			 ChannelDataFlags flags, uint64 accessHash) {
			  channel->setAccessHash(accessHash);
			  channel->setName(name, QString());
			  channel->setFlags(flags);
		  };
	using Flag = ChannelDataFlag;
	const auto broadcast = session.data().channel(ChannelId(1171));
	configureChannel(broadcast, u"Boost menu regression channel"_q,
					 Flag::Creator | Flag::Broadcast | Flag::CanGetStatistics
						 | Flag::CanViewRevenue,
					 117100);
	const auto group = session.data().channel(ChannelId(1172));
	configureChannel(group, u"Boost menu regression group"_q,
					 Flag::Creator | Flag::Forum | Flag::CanGetStatistics
						 | Flag::CanViewRevenue,
					 117200);
	const auto broadcastHistory = session.data().history(broadcast);
	const auto groupHistory = session.data().history(group);
	const auto forum = group->forum();
	const auto topic = forum
						   ? forum->applyTopicAdded(
								 MsgId(1173), u"Boost menu regression topic"_q,
								 0, DocumentId(), session.userPeerId(), 1, true)
						   : nullptr;
	if (!broadcastHistory || !groupHistory || !topic) {
		std::fprintf(stderr,
					 "Boost menu regression failed: session=%s could not "
					 "create menu peers.\n",
					 sessionName);
		return false;
	}
	const auto contains = [](const QStringList &names,
							 const QString &expected) {
		return std::find(names.begin(), names.end(), expected) != names.end();
	};
	const auto checkEntry = [&](const PeerMenuSnapshot &menu,
								const QString &expected, bool shouldBePresent,
								const char *surface) {
		const auto actionPresent = contains(menu.actions, expected);
		const auto accessiblePresent = contains(menu.accessibleNames, expected);
		const auto keyboardPresent = contains(menu.keyboardNames, expected);
		if ((actionPresent != shouldBePresent)
			|| (accessiblePresent != shouldBePresent)
			|| (keyboardPresent != shouldBePresent)) {
			std::fprintf(stderr,
						 "Boost menu regression failed: session=%s surface=%s "
						 "expected=%d "
						 "action=%d accessibility=%d keyboard=%d label=%s.\n",
						 sessionName, surface, shouldBePresent, actionPresent,
						 accessiblePresent, keyboardPresent,
						 qPrintable(expected));
			return false;
		}
		return true;
	};
	const auto channelChat
		= SnapshotPeerMenu(controller, Dialogs::Key(broadcastHistory),
						   Dialogs::EntryState::Section::History);
	const auto groupChat
		= SnapshotPeerMenu(controller, Dialogs::Key(groupHistory),
						   Dialogs::EntryState::Section::History);
	const auto groupChatsList
		= SnapshotPeerMenu(controller, Dialogs::Key(groupHistory),
						   Dialogs::EntryState::Section::ChatsList);
	const auto channelProfile
		= SnapshotPeerMenu(controller, Dialogs::Key(broadcastHistory),
						   Dialogs::EntryState::Section::Profile);
	const auto groupProfile
		= SnapshotPeerMenu(controller, Dialogs::Key(groupHistory),
						   Dialogs::EntryState::Section::Profile);
	const auto topicMenu = SnapshotPeerMenu(
		controller, Dialogs::Key(topic), Dialogs::EntryState::Section::Replies);
	const auto boostsChannel = tr::lng_boost_channel_button(tr::now);
	const auto boostsGroup = tr::lng_boost_group_button(tr::now);
	const auto boosts = tr::lng_boosts_title(tr::now);
	const auto statistics = tr::lng_stats_title(tr::now);
	const auto earnings = tr::lng_channel_earn_title(tr::now);
	const auto match
		= checkEntry(channelChat, boostsChannel, supported, "channel chat")
		  && checkEntry(groupChat, boostsGroup, supported, "group chat")
		  && checkEntry(groupChatsList, boostsGroup, supported, "chat list")
		  && checkEntry(channelProfile, boosts, supported, "channel profile")
		  && checkEntry(groupProfile, boosts, supported, "group profile")
		  && checkEntry(topicMenu, boostsGroup, supported, "topic")
		  && checkEntry(channelProfile, statistics, true, "channel profile")
		  && checkEntry(channelProfile, earnings, true, "channel profile")
		  && checkEntry(groupProfile, statistics, true, "group profile")
		  && checkEntry(groupProfile, earnings, true, "group profile");
	if (match) {
		std::fprintf(
			stderr,
			"Boost menu visibility regression passed: session=%s supported=%d; "
			"menu actions and accessibility items match.\n",
			sessionName, supported);
	}
	return match;
}

[[nodiscard]] bool WaitForMainQueueBarrier();

[[nodiscard]] bool
RunTeagramBrandingRegression(not_null<Window::SessionController *> controller,
							 const char *sessionName) {
	const auto fail = [&](const char *what) {
		std::fprintf(
			stderr, "Teagram branding regression failed: session=%s case=%s.\n",
			sessionName, what);
		return false;
	};
	{
		const auto menu = std::make_unique<Window::MainMenu>(
			controller->widget().get(), controller);
		const auto labels = menu->findChildren<QWidget *>();
		const auto hasTeagramFooter
			= std::any_of(labels.begin(), labels.end(), [](const auto widget) {
				  const auto label = dynamic_cast<Ui::FlatLabel *>(widget);
				  return label && label->accessibilityName() == u"Teagram"_q;
			  });
		if (!hasTeagramFooter) {
			return fail("main_menu_footer_name");
		}
	}
	if (controller->isLayerShown()) {
		controller->hideLayer(anim::type::instant);
	}
	const auto box = controller->show(Box(AboutBox), Ui::LayerOption::KeepOther,
									  anim::type::instant);
	QCoreApplication::processEvents();
	const auto content = box.get();
	const auto layer = content ? content->parentWidget() : nullptr;
	if (!layer) {
		controller->hideLayer(anim::type::instant);
		return fail("about_box_did_not_open");
	}
	auto visibleLabels = QStringList();
	for (const auto widget : layer->findChildren<QWidget *>()) {
		if (const auto label = dynamic_cast<Ui::FlatLabel *>(widget)) {
			visibleLabels.push_back(label->accessibilityName());
		}
	}
	const auto visibleText = visibleLabels.join(u"\n"_q);
	const auto hasTeagramTitle = visibleLabels.contains(u"Teagram"_q);
	const auto hasLicense = visibleText.contains(u"GNU GPL"_q);
	const auto hasSourceCode = visibleText.contains(u"GitHub"_q);
	const auto hasProtocolAttribution
		= visibleText.contains(u"Based on Telegram Desktop"_q);
	const auto hasNoTelegramHelpLinks
		= !visibleText.contains(u"Telegram API"_q)
		  && !visibleText.contains(u"Telegram FAQ"_q);
	const auto matches = hasTeagramTitle && hasLicense && hasSourceCode
						 && hasProtocolAttribution && hasNoTelegramHelpLinks;
	controller->hideLayer(anim::type::instant);
	if (!matches) {
		return fail("about_box_copy");
	}
	controller->showSettings();
	const auto closeSettings = gsl::finally([&] {
		controller->window().hideSettingsAndLayer(anim::type::instant);
	});
	if (!WaitForMainQueueBarrier()) {
		return fail("settings_did_not_open");
	}
	QCoreApplication::processEvents();
	const auto settings = controller->activeLayerSection();
	if (!settings) {
		return fail("settings_did_not_open");
	}
	const auto collectSettingsNames = [](QWidget *root) {
		auto result = QStringList();
		for (const auto widget : root->findChildren<QWidget *>()) {
			if (const auto label = dynamic_cast<Ui::FlatLabel *>(widget)) {
				result.push_back(label->accessibilityName());
			} else if (const auto button
					   = dynamic_cast<Ui::SettingsButton *>(widget)) {
				result.push_back(button->accessibilityName());
			}
		}
		return result;
	};
	const auto hasNoTelegramHelp = [](const QStringList &names) {
		const auto text = names.join(u"\n"_q);
		return !text.contains(u"Telegram FAQ"_q)
			   && !text.contains(u"Telegram Features"_q)
			   && !text.contains(u"Ask a Question"_q)
			   && !text.contains(u"Telegram Support"_q);
	};
	for (const auto &restoredEntry : {
			 u"Telegram FAQ"_q,
			 u"Telegram Features"_q,
			 u"Ask a Question"_q,
		 }) {
		QWidget probe;
		const auto button = std::make_unique<Ui::SettingsButton>(
			&probe, rpl::single(restoredEntry));
		const auto probeNames = collectSettingsNames(&probe);
		if (button->accessibilityName() != restoredEntry
			|| !probeNames.contains(restoredEntry)
			|| hasNoTelegramHelp(probeNames)) {
			return fail("settings_help_restoration_detection");
		}
	}
	if (!hasNoTelegramHelp(collectSettingsNames(settings))) {
		return fail("settings_telegram_help");
	}
	return true;
}

// Stories and call controls are presentation-gated per owning session. The
// admin box checks run their own save computation, so checkbox-only saves
// that drop hidden rights fail here and in the standalone save cases.
class RegressionBoxCloseEventTrace final : public QObject {
  public:
	explicit RegressionBoxCloseEventTrace(not_null<QWidget *> root);
	~RegressionBoxCloseEventTrace() override;

	void setPhase(const char *phase);
	void resetForBox();
	void boxClosing(const char *caseName, bool targetActive,
					bool activeAccountUnchanged, bool layerShown);
	[[nodiscard]] bool closed() const;
	bool eventFilter(QObject *watched, QEvent *event) override;

  private:
	QPointer<QWidget> _root;
	const char *_phase = "show";
	const char *_closeSite = "none";
	const char *_closeEventPhase = "none";
	const char *_event = "none";
	const char *_eventWidget = "none";
	const char *_input = "none";
	const char *_inputWidget = "none";
	const char *_inputPhase = "none";
	QElapsedTimer _eventAge;
	QElapsedTimer _inputAge;
	int _key = 0;
	int _button = 0;
	bool _closed = false;
};

[[nodiscard]] QString RegressionBoxCloseCallStack() {
#if defined(Q_OS_WIN)
	return u"unavailable"_q;
#else
	void *frames[32] = {};
	const auto count = backtrace(frames, 32);
	if (count <= 0) {
		return u"unavailable"_q;
	}
	const auto symbols = backtrace_symbols(frames, count);
	if (!symbols) {
		return u"unavailable"_q;
	}
	auto result = QStringList();
	for (auto i = 0; i != count; ++i) {
		result.push_back(QString::fromLocal8Bit(symbols[i]));
	}
	std::free(symbols);
	return result.join(u" <- "_q);
#endif
}

RegressionBoxCloseEventTrace::RegressionBoxCloseEventTrace(
	not_null<QWidget *> root)
	: _root(root.get()) {
	QCoreApplication::instance()->installEventFilter(this);
}

RegressionBoxCloseEventTrace::~RegressionBoxCloseEventTrace() {
	if (const auto app = QCoreApplication::instance()) {
		app->removeEventFilter(this);
	}
}

void RegressionBoxCloseEventTrace::setPhase(const char *phase) {
	_phase = phase;
}

void RegressionBoxCloseEventTrace::resetForBox() {
	_phase = "show";
	_closeSite = "none";
	_closeEventPhase = "none";
	_event = "none";
	_eventWidget = "none";
	_input = "none";
	_inputWidget = "none";
	_inputPhase = "none";
	_eventAge.invalidate();
	_inputAge.invalidate();
	_key = 0;
	_button = 0;
	_closed = false;
}

void RegressionBoxCloseEventTrace::boxClosing(const char *caseName,
											  bool targetActive,
											  bool activeAccountUnchanged,
											  bool layerShown) {
	const auto callStack = RegressionBoxCloseCallStack();
	_closeEventPhase = _phase;
	_closeSite = "unresolved";
	const auto layerStackFrame = callStack.contains(u"LayerStackWidget"_q);
	if (layerStackFrame && callStack.contains(u"backgroundClicked"_q)) {
		_closeSite = "LayerStackWidget::backgroundClicked";
	} else if (layerStackFrame && callStack.contains(u"keyPressEvent"_q)) {
		_closeSite = "escape";
	} else if (layerStackFrame && callStack.contains(u"closeLayer"_q)) {
		_closeSite = "LayerStackWidget::closeLayer";
	}
	const auto eventAge = _eventAge.isValid() ? _eventAge.elapsed() : -1;
	const auto inputAge = _inputAge.isValid() ? _inputAge.elapsed() : -1;
	const auto callStackBytes = callStack.toUtf8();
	std::fprintf(stderr,
				 "Session controls regression: admin_box_closing case=%s "
				 "phase=%s close_site=%s close_event_phase=%s "
				 "call_stack=%s "
				 "last_event=%s event_widget=%s "
				 "event_age_ms=%lld "
				 "last_input=%s input_widget=%s key=%d button=%d "
				 "input_phase=%s input_age_ms=%lld target_active=%d "
				 "account_unchanged=%d "
				 "layer_shown=%d.\n",
				 caseName, _phase, _closeSite, _closeEventPhase,
				 callStackBytes.constData(), _event, _eventWidget,
				 static_cast<long long>(eventAge), _input, _inputWidget, _key,
				 _button, _inputPhase, static_cast<long long>(inputAge),
				 targetActive, activeAccountUnchanged, layerShown);
	_closed = true;
}

bool RegressionBoxCloseEventTrace::closed() const { return _closed; }

bool RegressionBoxCloseEventTrace::eventFilter(QObject *watched,
											   QEvent *event) {
	if (event->type() == QEvent::ApplicationDeactivate) {
		_event = "application_deactivate";
		_eventWidget = "QCoreApplication";
		_eventAge.start();
		return false;
	}
	const auto root = _root.data();
	const auto widget = qobject_cast<QWidget *>(watched);
	if (!root || !widget || (widget != root && !root->isAncestorOf(widget))) {
		return false;
	}
	const auto record = [&](const char *name, int key, int button, bool input) {
		_event = name;
		_eventWidget = widget->metaObject()->className();
		_eventAge.start();
		if (input) {
			_input = name;
			_inputWidget = _eventWidget;
			_inputPhase = _phase;
			_key = key;
			_button = button;
			_inputAge.start();
		}
	};
	switch (event->type()) {
	case QEvent::KeyPress: {
		const auto keyEvent = static_cast<QKeyEvent *>(event);
		record("key_press", keyEvent->key(), 0, true);
	} break;
	case QEvent::MouseButtonPress:
	case QEvent::MouseButtonRelease: {
		const auto mouseEvent = static_cast<QMouseEvent *>(event);
		record(event->type() == QEvent::MouseButtonPress ? "mouse_press"
														 : "mouse_release",
			   0, int(mouseEvent->button()), true);
	} break;
	case QEvent::WindowDeactivate:
		record("window_deactivate", 0, 0, false);
		break;
	case QEvent::FocusOut:
		record("focus_out", 0, 0, false);
		break;
	case QEvent::Shortcut:
		record("shortcut", 0, 0, true);
		break;
	default:
		break;
	}
	return false;
}

[[nodiscard]] bool RunStoryControlsVisibilityRegression(
	not_null<Window::SessionController *> controller, bool supported,
	const char *sessionName) {
	auto &session = controller->session();
	const auto fail = [&](const char *what) {
		std::fprintf(stderr,
					 "Session controls regression failed: session=%s "
					 "supported=%d case=%s.\n",
					 sessionName, supported, what);
		return false;
	};
	auto &app = Core::App();
	const auto targetWindow = &controller->window();
	auto trace = std::make_shared<RegressionBoxCloseEventTrace>(
		not_null<QWidget *>(controller->widget().get()));
	const auto activeAccount = &app.domain().active();
	const auto activeAccountWindow
		= app.separateWindowFor(not_null<Main::Account *>(activeAccount));
	if (!activeAccountWindow) {
		return fail("active_account_window");
	}
	const auto targetShouldBeInactive = activeAccountWindow != targetWindow;
	if (session.storiesSupported() != supported) {
		return fail("capability");
	}
	const auto callsSupported = session.callsSupported();
	if (callsSupported != supported) {
		return fail("call_capability");
	}
	if (controller->window().isLayerShown()) {
		controller->window().hideSettingsAndLayer(anim::type::instant);
	}
	QCoreApplication::processEvents();
	if (controller->window().isLayerShown()) {
		return fail("layer_stack_reset");
	}

	{
		const auto menu = std::make_unique<Window::MainMenu>(
			controller->widget().get(), controller);
		if (menu->myProfileRowPresentForRegressionTest() != supported
			|| menu->topDividerShownForRegressionTest() != supported
			|| menu->callsRowPresentForRegressionTest() != callsSupported) {
			return fail("main_menu_feature_rows");
		}
	}

	using Right = ChatAdminRight;
	using Rights = ChatAdminRights;
	const auto stories = Ui::EditPeer::AdminRights::StoryRights();
	const auto labelsHaveStories = [&](Data::AdminRightsSetOptions options) {
		auto all = Rights();
		for (const auto &entry : AdminRightLabels(options)) {
			all |= entry.flags;
		}
		const auto transfer = AdminRightsForOwnershipTransfer(options);
		return ((all & stories) == stories)
			   && ((transfer & stories) == stories);
	};
	const auto labelsHaveNoStories = [&](Data::AdminRightsSetOptions options) {
		auto all = Rights();
		for (const auto &entry : AdminRightLabels(options)) {
			all |= entry.flags;
		}
		const auto transfer = AdminRightsForOwnershipTransfer(options);
		return !(all & stories) && !(transfer & stories);
	};
	const auto labelsHaveManageCall = [&](Data::AdminRightsSetOptions options) {
		auto all = Rights();
		for (const auto &entry : AdminRightLabels(options)) {
			all |= entry.flags;
		}
		const auto transfer = AdminRightsForOwnershipTransfer(options);
		return (all & Right::ManageCall) && (transfer & Right::ManageCall);
	};
	const auto labelOptions = std::vector<Data::AdminRightsSetOptions>{
		{.storiesSupported = supported, .callsSupported = callsSupported},
		{.isGroup = true,
		 .storiesSupported = supported,
		 .callsSupported = callsSupported},
		{.isGroup = true,
		 .isForum = true,
		 .storiesSupported = supported,
		 .callsSupported = callsSupported},
	};
	for (const auto &options : labelOptions) {
		if (supported ? !labelsHaveStories(options)
					  : !labelsHaveNoStories(options)) {
			return fail("admin_right_labels_and_transfer");
		}
		if (labelsHaveManageCall(options) != callsSupported) {
			return fail("admin_right_manage_call_label");
		}
	}

	using Flag = ChannelDataFlag;
	const auto channel = session.data().channel(ChannelId(1181));
	channel->setAccessHash(118100);
	channel->setName(u"Story controls regression channel"_q, QString());
	channel->setFlags(Flag::Creator | Flag::Broadcast);
	channel->setLoadedStatus(PeerData::LoadedStatus::Normal);
	const auto channelPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*channel));
	if (channelPeer->canManageGroupCall() != callsSupported) {
		return fail("group_call_permission");
	}
	const auto history = session.data().history(channel);
	const auto group = session.data().channel(ChannelId(1184));
	group->setAccessHash(118400);
	group->setName(u"Call controls regression group"_q, QString());
	group->setFlags(Flag::Creator | Flag::Forum);
	group->setLoadedStatus(PeerData::LoadedStatus::Normal);
	const auto groupPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*group));
	if (groupPeer->canManageGroupCall() != callsSupported) {
		return fail("group_call_permission");
	}
	const auto groupHistory = session.data().history(group);
	const auto forum = group->forum();
	const auto topic
		= forum ? forum->applyTopicAdded(
					  MsgId(1185), u"Call controls regression topic"_q, 0,
					  DocumentId(), session.userPeerId(), 1, true)
				: nullptr;
	const auto channelCallMenu
		= SnapshotVideoChatMenu(controller, Dialogs::Key(history));
	const auto groupCallMenu
		= SnapshotVideoChatMenu(controller, Dialogs::Key(groupHistory));
	const auto contains = [](const QStringList &names,
							 const QString &expected) {
		return std::find(names.begin(), names.end(), expected) != names.end();
	};
	const auto menuEntryMatches = [&](const PeerMenuSnapshot &menu,
									  const QString &expected) {
		const auto inActions = contains(menu.actions, expected);
		const auto inAccessibility = contains(menu.accessibleNames, expected);
		const auto inKeyboard = contains(menu.keyboardNames, expected);
		return (inActions == callsSupported)
			   && (inAccessibility == callsSupported)
			   && (inKeyboard == callsSupported);
	};
	const auto groupCall = tr::lng_menu_start_group_call(tr::now);
	const auto groupCallScheduled
		= tr::lng_menu_start_group_call_scheduled(tr::now);
	const auto groupCallWith = tr::lng_menu_start_group_call_with(tr::now);
	const auto liveStream = tr::lng_menu_start_group_call_channel(tr::now);
	const auto liveStreamScheduled
		= tr::lng_menu_start_group_call_scheduled_channel(tr::now);
	const auto liveStreamWith
		= tr::lng_menu_start_group_call_with_channel(tr::now);
	const auto videoChatOptions
		= tr::lng_menu_start_group_call_options(tr::now);
	const auto forumMenu
		= SnapshotPeerMenu(controller, Dialogs::Key(groupHistory),
						   Dialogs::EntryState::Section::ChatsList);
	if (!topic || !menuEntryMatches(groupCallMenu, groupCall)
		|| !menuEntryMatches(groupCallMenu, groupCallScheduled)
		|| !menuEntryMatches(groupCallMenu, groupCallWith)
		|| !menuEntryMatches(channelCallMenu, liveStream)
		|| !menuEntryMatches(channelCallMenu, liveStreamScheduled)
		|| !menuEntryMatches(channelCallMenu, liveStreamWith)
		|| !menuEntryMatches(forumMenu, videoChatOptions)) {
		return fail("video_chat_menus_accessibility_and_keyboard");
	}
	{
		const auto privateUser
			= session.data().processUsers(MTP_vector<MTPUser>({
				RegressionUser(UserId(1186), false, u"1186"_q, false),
			}));
		if (!privateUser) {
			return fail("private_call_fixture");
		}
		const auto privateHistory = session.data().history(privateUser);
		if (!privateHistory) {
			return fail("private_call_history");
		}
		Info::Profile::TopBar profileTopBar(
			controller->widget().get(),
			Info::Profile::TopBar::Descriptor{
				.controller = controller,
				.key = Info::Key(not_null<PeerData *>(privateUser)),
				.wrap = rpl::single(Info::Wrap::Layer),
				.backToggles = rpl::single(false),
				.showFinished = rpl::never<>(),
				.customStatus = rpl::never<TextWithEntities>(),
			});
		if (profileTopBar.callActionPresentForRegressionTest()
			!= callsSupported) {
			return fail("profile_call_button");
		}
		HistoryView::TopBarWidget topBar(controller->widget().get(),
										 controller);
		topBar.setActiveChat(
			Dialogs::EntryState{.key = Dialogs::Key(privateHistory)}, nullptr);
		topBar.updateControlsVisibility();
		if (topBar.callButtonHiddenForRegressionTest() != !callsSupported) {
			return fail("private_call_button");
		}
		topBar.setActiveChat(
			Dialogs::EntryState{.key = Dialogs::Key(groupHistory)}, nullptr);
		topBar.updateControlsVisibility();
		if (topBar.groupCallButtonHiddenForRegressionTest()
			!= !callsSupported) {
			return fail("group_call_button");
		}
	}
	const auto archive = tr::lng_stories_archive_button(tr::now);
	for (const auto section : {
			 Dialogs::EntryState::Section::History,
			 Dialogs::EntryState::Section::Profile,
		 }) {
		const auto menu
			= SnapshotPeerMenu(controller, Dialogs::Key(history), section);
		if (contains(menu.actions, archive) != supported
			|| contains(menu.accessibleNames, archive) != supported
			|| contains(menu.keyboardNames, archive) != supported) {
			return fail("own_channel_story_archive");
		}
	}

	const auto admin = session.data().user(UserId(1182));
	auto adminBoxAccountUnchanged = true;
	const auto openAdminBox = [&](const char *caseName, Rights existing) {
		auto box = Box<EditAdminBox>(channelPeer, admin,
									 ChatAdminRightsInfo(existing), QString(),
									 TimeId(0), nullptr);
		box->setSaveCallback([](ChatAdminRightsInfo, ChatAdminRightsInfo,
								const std::optional<QString> &) {});
		box->boxClosing()
			| rpl::on_next(
				[=] {
					trace->boxClosing(
						caseName, Core::App().activeWindow() == targetWindow,
						&Core::App().domain().active() == activeAccount,
						controller->window().isLayerShown());
				},
				box->lifetime());
		const auto targetActiveBeforeShow = app.activeWindow() == targetWindow;
		trace->setPhase("show");
		auto result = controller->window().show(
			std::move(box), Ui::LayerOption::KeepOther, anim::type::instant);
		const auto opened = bool(result);
		const auto targetActiveAfterShow = app.activeWindow() == targetWindow;
		const auto accountUnchangedAfterShow
			= &app.domain().active() == activeAccount;
		trace->setPhase("process_events");
		QCoreApplication::processEvents();
		const auto targetActiveAfterEvents = app.activeWindow() == targetWindow;
		const auto accountUnchangedAfterEvents
			= &app.domain().active() == activeAccount;
		const auto activeAccountUnchanged
			= accountUnchangedAfterShow && accountUnchangedAfterEvents;
		adminBoxAccountUnchanged = activeAccountUnchanged;
		trace->setPhase("inspect");
		if (targetShouldBeInactive) {
			std::fprintf(
				stderr,
				"Session controls regression: admin_box_window_state "
				"case=%s opened=%d target_active_before_show=%d "
				"target_active_after_show=%d "
				"target_active_after_events=%d account_unchanged=%d.\n",
				caseName, opened, targetActiveBeforeShow, targetActiveAfterShow,
				targetActiveAfterEvents, activeAccountUnchanged);
		}
		if (!result) {
			std::fprintf(
				stderr,
				"Session controls regression: admin_box_lifetime opened=%d "
				"after_process_events=0 layer_shown=%d close_seen=%d "
				"target_active=%d account_unchanged=%d.\n",
				opened, controller->window().isLayerShown(), trace->closed(),
				app.activeWindow() == targetWindow, activeAccountUnchanged);
		}
		return result;
	};
	const auto visibleChannel = Rights(Right::ChangeInfo) | Right::PostMessages
								| Right::EditMessages | Right::DeleteMessages
								| Right::InviteByLinkOrAdd | Right::ManageCall
								| Right::ManageDirect | Right::BanUsers;
	const auto adminCase = [&](const char *name, Rights existingStories) {
		const auto existing = visibleChannel | existingStories | Right::Other;
		trace->resetForBox();
		auto box = openAdminBox(name, existing);
		if (!adminBoxAccountUnchanged) {
			return fail("active_account_changed_during_admin_box");
		}
		if (!box) {
			std::fprintf(
				stderr,
				"Session controls regression failed: session=%s supported=%d "
				"case=admin_box_not_shown admin_case=%s layer_shown=%d.\n",
				sessionName, supported, name,
				controller->window().isLayerShown());
			return false;
		}
		const auto visible = box->visibleRightsForRegressionTest();
		const auto checked = box->checkedRightsForRegressionTest();
		const auto saved = box->rightsToSaveForRegressionTest(
			checked & ~Rights(Right::PostMessages));
		const auto expected
			= (existing & ~Rights(Right::PostMessages)) | Right::Other;
		const auto rowsMatch
			= supported ? ((visible & stories) == stories)
						: (!(visible & stories) && !(checked & stories));
		const auto callRowMatches
			= bool(visible & Right::ManageCall) == callsSupported;
		trace->setPhase("test_hide_layer");
		controller->hideLayer(anim::type::instant);
		trace->setPhase("test_hide_layer_process_events");
		QCoreApplication::processEvents();
		if (!rowsMatch || !callRowMatches
			|| (saved.value() != expected.value())) {
			std::fprintf(stderr,
						 "Story controls regression: case=%s visible=%d "
						 "checked=%d saved=%d expected=%d.\n",
						 name, int(visible.value()), int(checked.value()),
						 int(saved.value()), int(expected.value()));
			return fail(name);
		}
		return true;
	};
	if (!adminCase("existing_admin_all_story_rights", stories)
		|| !adminCase("existing_admin_no_story_rights", Rights())
		|| !adminCase("existing_admin_mixed_story_rights",
					  Rights(Right::PostStories) | Right::DeleteStories)) {
		return false;
	}
	{
		trace->resetForBox();
		auto box = openAdminBox("new_admin", Rights());
		if (!adminBoxAccountUnchanged) {
			return fail("active_account_changed_during_admin_box");
		}
		if (!box) {
			return fail("new_admin_box");
		}
		const auto checked = box->checkedRightsForRegressionTest();
		const auto saved = box->rightsToSaveForRegressionTest(checked);
		trace->setPhase("test_hide_layer");
		controller->hideLayer(anim::type::instant);
		trace->setPhase("test_hide_layer_process_events");
		QCoreApplication::processEvents();
		const auto savedStories = (saved & stories);
		const auto expectedStories = supported ? stories : Rights();
		if ((savedStories.value() != expectedStories.value())
			|| (!callsSupported && (saved & Right::ManageCall))
			|| ((saved & visibleChannel).value()
				!= (checked & visibleChannel).value())) {
			return fail("new_admin_story_defaults");
		}
	}
	if (!supported) {
		// Offering a bot's default rights looks up its current rights
		// first. Closing the chooser before the reply must leave nothing
		// to run against the destroyed controller.
		auto capture = ChannelSaveRequestCapture{
			.instance = &session.mtp(),
		};
		const auto restoreCapture = gsl::finally(
			[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
				gChannelSaveRequestCapture = previous;
			});
		const auto bot = session.data().processUsers(
			MTP_vector<MTPUser>({RegressionBotUser(UserId(1183))}));
		if (!bot || !bot->botInfo) {
			return fail("bot_lookup_fixture");
		}
		bot->botInfo->channelAdminRights = Rights(Right::ChangeInfo) | stories;
		const auto lookup
			= MTPchannels_GetParticipant(channel->inputChannel(), bot->input());
		const auto reply = MTP_channels_channelParticipant(
			MTP_channelParticipantAdmin(
				MTP_flags(0), MTP_long(peerToUser(bot->id).bare), MTPlong(),
				MTP_long(session.userId().bare), MTP_int(0),
				AdminRightsToMTP(ChatAdminRightsInfo(Rights(Right::ChangeInfo)
													 | Right::PostStories)),
				MTPstring()),
			MTP_vector<MTPChat>(0), MTP_vector<MTPUser>(0));
		const auto startLookup = [&] {
			capture.requests.clear();
			auto chooser = std::make_unique<AddBotToGroupBoxController>(
				controller, bot, AddBotToGroupBoxController::Scope::All,
				QString(), ChatAdminRights());
			auto row = PeerListRow(channelPeer);
			chooser->rowClicked(&row);
			return chooser;
		};
		const auto hideLayers = [&] {
			if (controller->isLayerShown()) {
				controller->hideLayer(anim::type::instant);
			}
			QCoreApplication::processEvents();
		};
		hideLayers();
		auto chooser = startLookup();
		if (controller->isLayerShown()
			|| !ReplyToChannelSaveRequestForRegressionTest(capture, 0, lookup,
														   reply)) {
			return fail("bot_lookup_request");
		}
		QCoreApplication::processEvents();
		const auto opened = controller->isLayerShown();
		hideLayers();
		chooser = nullptr;
		if (!opened) {
			return fail("bot_lookup_opens_editor");
		}

		chooser = startLookup();
		chooser = nullptr;
		if (!ReplyToChannelSaveRequestForRegressionTest(capture, 0, lookup,
														reply)) {
			return fail("bot_lookup_after_dismissal_request");
		}
		QCoreApplication::processEvents();
		if (controller->isLayerShown()) {
			hideLayers();
			return fail("bot_lookup_after_dismissal");
		}
	}

	const auto resetSections = [&] {
		if (controller->isLayerShown()) {
			controller->hideLayer(anim::type::instant);
		}
		controller->clearSectionStack(Window::SectionShow(
			anim::type::instant, anim::activation::background));
		QCoreApplication::processEvents();
	};
	auto &storiesData = session.data().stories();
	const auto linkTo = [&](QString storyParam, int albumId) {
		auto info = Window::PeerByLinkInfo();
		info.usernameOrId = peerToChannel(channel->id);
		info.storyParam = storyParam;
		info.storyAlbumId = albumId;
		return info;
	};
	if (supported) {
		resetSections();
		const auto toastBefore
			= controller
				  ->featureUnavailableOnServerToastCallsForRegressionTest();
		controller->showPeerByLink(linkTo(u"1"_q, 0));
		QCoreApplication::processEvents();
		if ((controller->featureUnavailableOnServerToastCallsForRegressionTest()
			 != toastBefore)
			|| (controller->activeChatCurrent().peer() == channelPeer.get())) {
			return fail("stock_story_link_not_refused");
		}
		resetSections();
	} else {
		if (storiesData.requestsPendingForRegressionTest()) {
			return fail("story_requests_pending_before_links");
		}
		const auto links
			= std::vector<std::pair<const char *, Window::PeerByLinkInfo>>{
				{"story_link", linkTo(u"1"_q, 0)},
				{"story_link_in_album", linkTo(u"1"_q, 2)},
				{"live_story_link", linkTo(u"live"_q, 0)},
				{"album_link", linkTo(QString(), 2)},
		};
		for (const auto &[name, info] : links) {
			resetSections();
			const auto toastBefore
				= controller
					  ->featureUnavailableOnServerToastCallsForRegressionTest();
			controller->showPeerByLink(info);
			QCoreApplication::processEvents();
			const auto toastShown
				= (controller
					   ->featureUnavailableOnServerToastCallsForRegressionTest()
				   == toastBefore + 1);
			const auto peerShown
				= (controller->activeChatCurrent().peer() == channelPeer.get());
			const auto noStoriesUi = controller->content()->isMainSectionShown()
									 && !ShownStoriesSection(controller);
			const auto noStoriesRequest
				= !storiesData.requestsPendingForRegressionTest();
			if (!toastShown || !peerShown || !noStoriesUi
				|| !noStoriesRequest) {
				std::fprintf(stderr,
							 "Story controls regression: case=%s toast=%d "
							 "peer=%d no-stories-ui=%d no-request=%d.\n",
							 name, toastShown, peerShown, noStoriesUi,
							 noStoriesRequest);
				return fail(name);
			}
		}
		resetSections();
	}

	std::fprintf(stderr,
				 "Story controls regression passed: session=%s supported=%d; "
				 "main menu, own-channel menus, admin rights and story links "
				 "match.\n",
				 sessionName, supported);
	return true;
}

[[nodiscard]] Window::SessionController *PrepareBlockedWithoutPinMiniAppFixture(
	not_null<Main::Account *> blank, UserId selfId,
	not_null<Window::Controller *> blankWindow) {
	blank->setSessionUserId(selfId);
	if (!blank->createSession(RegressionUser(selfId, true, QString()),
							  std::make_unique<Main::SessionSettings>())) {
		std::fprintf(
			stderr,
			"Mini-app open regression: could not create the blocked-session "
			"fixture.\n");
		return nullptr;
	}
	blank->mtp().dcOptions().constructBlocked();
	const auto blankController = blankWindow->sessionController()
									 ? blankWindow->sessionController()
									 : blank->session().tryResolveWindow();
	if (!blankController || (&blankController->session() != &blank->session())
		|| blank->mtp().dcOptions().hasCustomServer()
		|| !blank->mtp().dcOptions().blocked()
		|| blank->session().botAppsSupported()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: blocked fixture is not blocked-without-"
			"pin: blocked=%d custom=%d apps=%d controller=%p\n",
			blank->mtp().dcOptions().blocked(),
			blank->mtp().dcOptions().hasCustomServer(),
			blank->session().botAppsSupported(),
			static_cast<const void *>(blankController));
		blank->forcedLogOut();
		return nullptr;
	}
	const auto blankWasPremium = blank->session().premium();
	const auto blankPremiumEnabled
		= SetRegressionSessionPremium(&blank->session(), selfId, true);
	const auto blankSearchMatches = blankPremiumEnabled
									&& SettingsSearchMatchesExpected(
										&blank->session(), false, false, false);
	const auto blankPremiumRestored = SetRegressionSessionPremium(
		&blank->session(), selfId, blankWasPremium);
	if (!blankSearchMatches || !blankPremiumRestored) {
		std::fprintf(
			stderr, "Mini-app open regression: blocked fixture settings search "
					"did not match.\n");
		blank->forcedLogOut();
		return nullptr;
	}
	return blankController;
}

[[nodiscard]] bool RunExpiredSettingsDeepLinkTargetRegression(
	Core::Application &app, not_null<Main::Account *> blank,
	not_null<Window::Controller *> blankWindow,
	not_null<Window::SessionController *> stockController) {
	const auto cleanupBlank = gsl::finally([&] { blank->forcedLogOut(); });
	const auto expiredController = blankWindow->sessionController();
	if (!expiredController
		|| (&expiredController->session() != &blank->session())) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: expired controller did "
			"not belong to the blocked account.\n");
		return false;
	}
	const auto expiredControllerWeak = base::make_weak(expiredController);
	const auto expiredContext = QVariant::fromValue(ClickHandlerContext{
		.sessionWindow = expiredControllerWeak,
	});
	app.closeWindow(blankWindow.get());
	QCoreApplication::processEvents();
	if (!expiredControllerWeak.empty()) {
		std::fprintf(stderr,
					 "Settings deep link regression failed: closed controller "
					 "did not expire.\n");
		return false;
	}
	const auto stockWindowActivationResult
		= ActivateWindowForRegression(app, &stockController->window(), true);
	const auto stockWindowFocusCheckAvailable
		= (stockWindowActivationResult
		   == WindowActivationForRegressionResult::Activated);
	const auto activeWindowRestored
		= app.activeWindow() == &stockController->window();
	const auto activePrimaryWindowRestored
		= app.activePrimaryWindow() == &stockController->window();
	if (stockWindowActivationResult
			== WindowActivationForRegressionResult::Failed
		|| (stockWindowFocusCheckAvailable
			&& (!activeWindowRestored || !activePrimaryWindowRestored))) {
		std::fprintf(stderr,
					 "Settings deep link activation counts: active-window=%d "
					 "active-primary-window=%d focus-check=%d expected=1/1.\n",
					 activeWindowRestored, activePrimaryWindowRestored,
					 stockWindowFocusCheckAvailable);
		std::fprintf(
			stderr,
			"Settings deep link regression failed: stock window activation "
			"was not restored.\n");
		return false;
	}
	const auto expiredToastBefore
		= stockController
			  ->featureUnavailableOnServerToastCallsForRegressionTest();
	const auto expiredActiveBefore = app.activeWindow();
	const auto expiredHandled
		= app.openLocalUrl(u"tg://settings/premium"_q, expiredContext);
	QCoreApplication::processEvents();
	if (!expiredHandled || (stockController->content()->isMainSectionShown())
		|| stockController->isLayerShown()
		|| (stockController
				->featureUnavailableOnServerToastCallsForRegressionTest()
			!= expiredToastBefore)
		|| (app.activeWindow() != expiredActiveBefore)) {
		std::fprintf(
			stderr,
			"Settings deep link regression failed: expired target fell back "
			"to the stock account.\n");
		return false;
	}
	return true;
}

// The accepted refusal contract, observed instead of inferred: a refused
// mini-app open shows the shared unavailable-server toast on the owning
// session and leaves the webview path untouched, while a stock session keeps
// its opens, its existing app, and the activation of that app. A session
// pinned to a custom server, a session blocked with no custom pin, and
// a session whose window belongs to another account are all covered.
[[nodiscard]] bool RunMiniAppOpenRefusalRegression(
	Core::Application &app, UserId selfId, not_null<Main::Account *> stock,
	not_null<Main::Account *> pinned, not_null<Main::Account *> blank,
	not_null<Window::SessionController *> blankController,
	not_null<Window::Controller *> stockWindow,
	not_null<Window::Controller *> pinnedWindow) {
	const auto stockController = stockWindow->sessionController();
	const auto pinnedController = pinnedWindow->sessionController();
	if (!stockController || !pinnedController) {
		std::fprintf(
			stderr,
			"Mini-app open regression: no session controller: stock=%p "
			"pinned=%p\n",
			static_cast<const void *>(stockController),
			static_cast<const void *>(pinnedController));
		return false;
	}
	const auto stockControllerLifetime = base::make_weak(stockController);
	const auto pinnedControllerLifetime = base::make_weak(pinnedController);
	const auto blankControllerLifetime = base::make_weak(blankController.get());
	if (stock->mtp().dcOptions().hasCustomServer()
		|| stock->mtp().dcOptions().blocked()
		|| !pinned->mtp().dcOptions().hasCustomServer()
		|| pinned->mtp().dcOptions().blocked()
		|| !stock->session().botAppsSupported()
		|| pinned->session().botAppsSupported()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: fixture configuration is not stock "
			"and custom-pinned.\n");
		return false;
	}
	const auto stockChatAutomationRow
		= Settings::InformationChatAutomationRowPresentForRegressionTest(
			stockController);
	const auto pinnedChatAutomationRow
		= Settings::InformationChatAutomationRowPresentForRegressionTest(
			pinnedController);
	const auto stockSearchTabOrder = Dialogs::Suggestions::
		SearchTabOrderMatchesAppsSupportForRegressionTest(stockController);
	const auto pinnedSearchTabOrder = Dialogs::Suggestions::
		SearchTabOrderMatchesAppsSupportForRegressionTest(pinnedController);
	if (!stockChatAutomationRow || pinnedChatAutomationRow
		|| !stockSearchTabOrder || !pinnedSearchTabOrder) {
		std::fprintf(
			stderr,
			"Custom-server controls regression failed: automation=%d/%d, "
			"search tabs=%d/%d.\n",
			stockChatAutomationRow, pinnedChatAutomationRow,
			stockSearchTabOrder, pinnedSearchTabOrder);
		return false;
	}
	{
		const auto stockWasPremium = stock->session().premium();
		const auto pinnedWasPremium = pinned->session().premium();
		const auto restorePremium = gsl::finally([&] {
			const auto stockRestored = SetRegressionSessionPremium(
				&stock->session(), selfId, stockWasPremium);
			const auto pinnedRestored = SetRegressionSessionPremium(
				&pinned->session(), selfId, pinnedWasPremium);
			Expects(stockRestored && pinnedRestored);
		});
		if (!SetRegressionSessionPremium(&stock->session(), selfId, true)
			|| !SetRegressionSessionPremium(&pinned->session(), selfId, true)
			|| !SettingsSearchMatchesExpected(&stock->session(), true, true,
											  true)
			|| !SettingsSearchMatchesExpected(&pinned->session(), false, false,
											  false)
			|| !SettingsSearchMatchesExpected(&pinned->session(), false, false,
											  false)
			|| !SettingsSearchMatchesExpected(&stock->session(), true, true,
											  true)) {
			std::fprintf(
				stderr,
				"Mini-app open regression: Settings search results crossed "
				"stock and custom sessions.\n");
			return false;
		}
	}
	const auto regressionUserId = UserId(777);
	const auto stockBot = stock->session()
							  .data()
							  .peer(peerFromUser(regressionUserId))
							  ->asUser();
	const auto pinnedBot = pinned->session()
							   .data()
							   .peer(peerFromUser(regressionUserId))
							   ->asUser();
	if (!stockBot || !pinnedBot) {
		std::fprintf(
			stderr,
			"Mini-app open regression: no bot peer fixture in the sessions.\n");
		return false;
	}
	const auto stockAction = Api::SendAction(
		stock->session().data().history(stock->session().user()));
	const auto pinnedAction = Api::SendAction(
		pinned->session().data().history(pinned->session().user()));
	const auto appSource = InlineBots::WebViewSourceLinkApp{
		.appname = u"regression_app"_q,
		.token = u"token"_q,
	};

	// A stock session accepts the app open: that is the app the refusal on the
	// custom session must not touch.
	const auto cleanupStockWebViewOnExit = gsl::finally([&] {
		stock->session().attachWebView().cancel();
		stock->session().attachWebView().closeAll();
	});
	const auto stockBefore = ReadWebViewOpenCounters(&stock->session());
	if (!stock->session().attachWebView().open({
          .bot = stockBot,
          .context =
              {
                  .controller = stockController,
                  .action = stockAction,
                  .maySkipConfirmation = true,
              },
          .source = appSource,
      })) {
		std::fprintf(
			stderr,
			"Mini-app open regression: stock session refused an app link.\n");
		return false;
	}
	const auto stockOpened = ReadWebViewOpenCounters(&stock->session());
	if (!WebViewOpenDeltaMatches("stock app link", stockBefore, stockOpened, 0,
								 1, 1, 0, 1)) {
		return false;
	}

	// A custom-pinned session refuses every entry class and the username entry,
	// with the toast as the only observable effect.
	const auto pinnedBefore = ReadWebViewOpenCounters(&pinned->session());
	if (AcceptedMiniAppOpens(&pinned->session(), pinnedBot, pinnedController)
		!= 0) {
		std::fprintf(
			stderr,
			"Mini-app open regression: custom-pinned session accepted an "
			"entry-class open.\n");
		return false;
	}
	const auto pinnedRefused = ReadWebViewOpenCounters(&pinned->session());
	if (!WebViewOpenDeltaMatches("custom-pinned entry classes", pinnedBefore,
								 pinnedRefused, kRegressionEntryClassCount, 0,
								 0, 0, 0)) {
		return false;
	}
	if (pinned->session().attachWebView().openByUsername(
			pinnedController, pinnedAction, u"regression_bot"_q, QString(),
			false)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: custom-pinned session accepted a "
			"username open.\n");
		return false;
	}
	const auto pinnedUsername = ReadWebViewOpenCounters(&pinned->session());
	if (!WebViewOpenDeltaMatches("custom-pinned username open", pinnedRefused,
								 pinnedUsername, 1, 0, 0, 0, 0)) {
		return false;
	}
	std::fprintf(
		stderr,
		"Mini-app open refusal passed: custom-session toasts=%d/%d "
		"requests=%d/0 activations=%d/0 resolves=%d/0 instances=%d/0.\n",
		pinnedUsername.toasts - pinnedBefore.toasts,
		kRegressionEntryClassCount + 1,
		pinnedUsername.requests - pinnedBefore.requests,
		pinnedUsername.activations - pinnedBefore.activations,
		pinnedUsername.resolves - pinnedBefore.resolves,
		pinnedUsername.instances - pinnedBefore.instances);

	// An open whose window belongs to another account is refused without
	// a toast and without any webview side effect: no active-account
	// substitution, on the session that would have been substituted into.
	const auto guardBefore = ReadWebViewOpenCounters(&stock->session());
	if (stock->session().attachWebView().open({
          .bot = stockBot,
          .context =
              {
                  .controller = pinnedController,
                  .action = stockAction,
                  .maySkipConfirmation = true,
              },
          .source = InlineBots::WebViewSourceBotProfile{},
      })) {
		std::fprintf(
			stderr,
			"Mini-app open regression: a window of another account opened an "
			"app.\n");
		return false;
	}
	if (stock->session().attachWebView().openByUsername(
			pinnedController, stockAction, u"regression_bot"_q, QString(),
			false)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: a window of another account resolved "
			"an app.\n");
		return false;
	}
	const auto guardAfter = ReadWebViewOpenCounters(&stock->session());
	if (!WebViewOpenDeltaMatches("foreign window substitution", guardBefore,
								 guardAfter, 0, 0, 0, 0, 0)) {
		return false;
	}

	// The stock app survived every refusal on the custom session, and the same
	// open activates it instead of building a second one.
	const auto stockAlive = ReadWebViewOpenCounters(&stock->session());
	if (!WebViewOpenDeltaMatches("stock app after custom refusals", stockOpened,
								 stockAlive, 0, 0, 0, 0, 0)) {
		return false;
	}
	if (!stock->session().attachWebView().open({
          .bot = stockBot,
          .context =
              {
                  .controller = stockController,
                  .action = stockAction,
                  .maySkipConfirmation = true,
              },
          .source = appSource,
      })) {
		std::fprintf(
			stderr,
			"Mini-app open regression: stock session refused a repeat open.\n");
		return false;
	}
	const auto stockActivated = ReadWebViewOpenCounters(&stock->session());
	if (!WebViewOpenDeltaMatches("stock app activation", stockAlive,
								 stockActivated, 0, 0, 1, 0, 0)) {
		return false;
	}
	stock->session().attachWebView().cancel();
	stock->session().attachWebView().closeAll();

	// A link that names a chat opens that chat first, then the attach-bot open
	// is refused with the toast, and the chat stays shown.
	const auto contact = pinned->session().data().peer(peerFromUser(UserId(2)));
	const auto chatBefore = ReadWebViewOpenCounters(&pinned->session());
	pinnedController->showPeerHistory(contact);
	QCoreApplication::processEvents();
	const auto chatShown = pinnedController->dialogsEntryStateCurrent();
	const auto chatOpened = ReadWebViewOpenCounters(&pinned->session());
	if ((chatShown.key.peer() != contact.get())
		|| !WebViewOpenDeltaMatches("chat link opened the chat first",
									chatBefore, chatOpened, 0, 0, 0, 0, 0)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: attach link chat did not open before "
			"the refusal: peer=%p expected=%p\n",
			static_cast<const void *>(chatShown.key.peer()),
			static_cast<const void *>(contact.get()));
		return false;
	}
	if (pinned->session().attachWebView().openByUsername(
			pinnedController,
			Api::SendAction(pinned->session().data().history(contact)),
			u"regression_bot"_q, QString(), false)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: custom session accepted the attach link "
			"app.\n");
		return false;
	}
	const auto afterChatRefusal = pinnedController->dialogsEntryStateCurrent();
	const auto chatRefused = ReadWebViewOpenCounters(&pinned->session());
	if ((afterChatRefusal.key.peer() != contact.get())
		|| !WebViewOpenDeltaMatches("chat link attach refusal", chatOpened,
									chatRefused, 1, 0, 0, 0, 0)) {
		return false;
	}

	// A session blocked with no custom pin to fall back on refuses the same
	// matrix: the block alone is enough, with no custom server set.
	const auto blankBot = blank->session()
							  .data()
							  .peer(peerFromUser(regressionUserId))
							  ->asUser();
	const auto blankBefore = ReadWebViewOpenCounters(&blank->session());
	if (!blankBot
		|| AcceptedMiniAppOpens(&blank->session(), blankBot, blankController)
			   != 0) {
		std::fprintf(
			stderr,
			"Mini-app open regression: blocked-without-pin session accepted "
			"an open.\n");
		return false;
	}
	if (blank->session().attachWebView().openByUsername(
			blankController,
			Api::SendAction(
				blank->session().data().history(peerFromUser(selfId))),
			u"regression_bot"_q, QString(), false)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: blocked-without-pin session accepted "
			"a username open.\n");
		return false;
	}
	const auto blankRefused = ReadWebViewOpenCounters(&blank->session());
	if (!WebViewOpenDeltaMatches("blocked-without-pin refusals", blankBefore,
								 blankRefused, kRegressionEntryClassCount + 1,
								 0, 0, 0, 0)) {
		return false;
	}

	// A previously custom-pinned account can be restored into a blocked
	// config when its stored pin is unreadable; the durable marker retains it.
	auto pinnedServerRestored = false;
	const auto restorePinnedServerOnExit = gsl::finally([&] {
		if (!pinnedServerRestored) {
			const auto restored
				= ConfigurePinnedServer(pinned, RegressionServerKey());
			if (!restored || !pinned->mtp().dcOptions().hasCustomServer()
				|| pinned->mtp().dcOptions().blocked()) {
				std::fprintf(stderr,
							 "Mini-app open regression: scope-exit could not "
							 "restore the "
							 "custom pin: configured=%d custom=%d blocked=%d\n",
							 restored,
							 pinned->mtp().dcOptions().hasCustomServer(),
							 pinned->mtp().dcOptions().blocked());
			}
		}
	});
	pinned->local().writeCustomServerBlocked(false);
	pinned->mtp().dcOptions().constructBlocked();
	if (!pinned->mtp().config().blocked()
		|| pinned->mtp().dcOptions().hasCustomServer()
		|| !pinned->local().hasStoredCustomServer()
		|| pinned->local().customServerPinUnknown()
		|| pinned->session().botAppsSupported()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: fixture is not custom-plus-blocked: "
			"blocked=%d custom=%d stored-custom=%d pin-unknown=%d apps=%d\n",
			pinned->mtp().config().blocked(),
			pinned->mtp().dcOptions().hasCustomServer(),
			pinned->local().hasStoredCustomServer(),
			pinned->local().customServerPinUnknown(),
			pinned->session().botAppsSupported());
		return false;
	}
	const auto customBlockedBefore
		= ReadWebViewOpenCounters(&pinned->session());
	if (AcceptedMiniAppOpens(&pinned->session(), pinnedBot, pinnedController)
		!= 0) {
		std::fprintf(
			stderr,
			"Mini-app open regression: custom-plus-blocked session accepted "
			"an entry-class open.\n");
		return false;
	}
	if (pinned->session().attachWebView().openByUsername(
			pinnedController, pinnedAction, u"regression_bot"_q, QString(),
			false)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: custom-plus-blocked session accepted "
			"a username open.\n");
		return false;
	}
	const auto customBlockedRefused
		= ReadWebViewOpenCounters(&pinned->session());
	if (!WebViewOpenDeltaMatches("custom-plus-blocked refusals",
								 customBlockedBefore, customBlockedRefused,
								 kRegressionEntryClassCount + 1, 0, 0, 0, 0)) {
		return false;
	}
	const auto customPinConfigured
		= ConfigurePinnedServer(pinned, RegressionServerKey());
	pinnedServerRestored = true;
	if (!customPinConfigured || !pinned->mtp().dcOptions().hasCustomServer()
		|| pinned->mtp().dcOptions().blocked()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: could not restore the custom pin after "
			"the combined-state matrix: custom=%d blocked=%d\n",
			pinned->mtp().dcOptions().hasCustomServer(),
			pinned->mtp().dcOptions().blocked());
		return false;
	}

	// Deferred resolution, completed on demand. The seam runs the production
	// completion with its real guards: it opens for a live window of the
	// owning session, it refuses after that window is destroyed instead of
	// opening in the window that replaced it, and it dies with a session so
	// that a replacement session for the same user id gets nothing.
	const auto deferred = app.domain().add(MTP::Environment::Production);
	deferred->mtp().stopForServerEnrollment();
	deferred->setSessionUserId(selfId);
	if (!deferred->createSession(RegressionUser(selfId, true, QString()),
								 std::make_unique<Main::SessionSettings>())) {
		std::fprintf(stderr,
					 "Mini-app open regression: could not create the deferred "
					 "resolution fixture.\n");
		return false;
	}
	const auto botUser = RegressionBotUser(regressionUserId);
	const auto deferredBot = deferred->session().data().processUsers(
		MTP_vector<MTPUser>({botUser}));
	const auto firstWindow = app.ensureSeparateWindowFor(deferred);
	const auto firstController
		= firstWindow ? firstWindow->sessionController() : nullptr;
	if (!firstController || !deferredBot || !deferredBot->isBot()
		|| !deferred->session().botAppsSupported()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: deferred fixture has no stock session "
			"window with a bot peer.\n");
		return false;
	}

	// The seam opens when its guards pass, so every zero asserted below is a
	// refusal and not a no-op.
	const auto seamBefore = ReadWebViewOpenCounters(&deferred->session());
	if (!OpenMiniAppByUsername(&deferred->session(), firstController)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: stock session refused a username "
			"open.\n");
		return false;
	}
	const auto seamResolving = ReadWebViewOpenCounters(&deferred->session());
	if (!WebViewOpenDeltaMatches("stock deferred resolve", seamBefore,
								 seamResolving, 0, 0, 0, 1, 0)) {
		return false;
	}
	deferred->session().attachWebView().completePendingResolveForRegressionTest(
		not_null<PeerData *>(deferredBot));
	QCoreApplication::processEvents();
	const auto seamOpened = ReadWebViewOpenCounters(&deferred->session());
	if (!WebViewOpenDeltaMatches("completion with a live window opens the app",
								 seamResolving, seamOpened, 0, 1, 1, 0, 1)) {
		return false;
	}
	deferred->session().attachWebView().cancel();
	deferred->session().attachWebView().closeAll();

	// A completion that arrives after its window was destroyed must not use
	// the window that replaced it.
	const auto goneBefore = ReadWebViewOpenCounters(&deferred->session());
	if (!OpenMiniAppByUsername(&deferred->session(), firstController)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: stock session refused the second "
			"username open.\n");
		return false;
	}
	const auto goneResolving = ReadWebViewOpenCounters(&deferred->session());
	if (!WebViewOpenDeltaMatches("resolve in flight at window teardown",
								 goneBefore, goneResolving, 0, 0, 0, 1, 0)) {
		return false;
	}
	// Weak observations of the objects the pending completion is bound to,
	// taken before the teardown. Expiry is asserted, so no address that the
	// allocator can hand to the replacement is ever compared.
	const auto firstControllerWeak = base::make_weak(firstController);
	app.closeWindow(firstWindow);
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	if (!firstControllerWeak.empty()) {
		std::fprintf(stderr,
					 "Mini-app open regression: the closed window's controller "
					 "outlived the teardown.\n");
		return false;
	}
	if (!deferred->session().windows().empty()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: the closed window is still registered "
			"with the session.\n");
		return false;
	}
	const auto secondWindow = app.ensureSeparateWindowFor(deferred);
	QCoreApplication::processEvents();
	const auto secondController
		= secondWindow ? secondWindow->sessionController() : nullptr;
	// The premise of the refusal below, read off the live session: it has
	// exactly one window registered, the replacement, the account shows that
	// window, and the controller of that window serves this session.
	const auto firstRegistration = deferred->session().windows();
	if (!secondController || (firstRegistration.size() != 1)
		|| (*firstRegistration.begin()
			!= not_null<Window::SessionController *>(secondController))
		|| (app.separateWindowFor(deferred) != secondWindow)
		|| (&secondController->session() != &deferred->session())) {
		std::fprintf(
			stderr,
			"Mini-app open regression: the replacement window is not the one "
			"registered with the session: windows=%d\n",
			static_cast<int>(firstRegistration.size()));
		return false;
	}
	deferred->session().attachWebView().completePendingResolveForRegressionTest(
		not_null<PeerData *>(deferredBot));
	QCoreApplication::processEvents();
	const auto goneAfter = ReadWebViewOpenCounters(&deferred->session());
	if (!WebViewOpenDeltaMatches("completion after its window was destroyed",
								 goneResolving, goneAfter, 0, 0, 0, 0, 0)) {
		return false;
	}
	deferred->session().attachWebView().cancel();
	deferred->session().attachWebView().closeAll();

	// A resolution in flight when the session is destroyed. The completion is
	// taken out of the session first, so it can be run against the
	// replacement session: its guard is production code, and a retained copy
	// must refuse without touching the session that replaced the one it came
	// from.
	const auto diedBefore = ReadWebViewOpenCounters(&deferred->session());
	if (!OpenMiniAppByUsername(&deferred->session(), secondController)) {
		std::fprintf(
			stderr, "Mini-app open regression: stock session refused the third "
					"username open.\n");
		return false;
	}
	const auto diedResolving = ReadWebViewOpenCounters(&deferred->session());
	if (!WebViewOpenDeltaMatches("resolve in flight at session teardown",
								 diedBefore, diedResolving, 0, 0, 0, 1, 0)) {
		return false;
	}
	auto retained = deferred->session()
						.attachWebView()
						.takePendingResolveForRegressionTest();
	const auto diedWebviewWeak
		= base::make_weak(&deferred->session().attachWebView());
	const auto diedSessionWeak = base::make_weak(&deferred->session());
	const auto diedControllerWeak = base::make_weak(secondController);
	if (!retained || !diedWebviewWeak || !diedControllerWeak) {
		std::fprintf(stderr,
					 "Mini-app open regression: no completion retained for the "
					 "session teardown.\n");
		return false;
	}
	deferred->forcedLogOut();
	if (!diedSessionWeak.empty()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: teardown kept the session alive with a "
			"resolve in flight.\n");
		return false;
	}
	// Expiry, not an address: the session that owned the retained completion
	// is destroyed, and so is the window that owned its controller.
	if (!diedWebviewWeak.empty()) {
		std::fprintf(stderr,
					 "Mini-app open regression: the destroyed session kept its "
					 "webview.\n");
		return false;
	}
	app.closeWindow(secondWindow);
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	if (!diedControllerWeak.empty()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: the destroyed session kept its window "
			"controller.\n");
		return false;
	}
	// Closing the old window lets the domain remove its now-sessionless
	// account, so the replacement must be a fresh account with the same user
	// id.
	const auto replacement = app.domain().add(MTP::Environment::Production);
	replacement->mtp().stopForServerEnrollment();
	replacement->setSessionUserId(selfId);
	const auto replacementLifetime = base::make_weak(replacement.get());
	const auto stockWasPremium = stock->session().premium();
	const auto pinnedWasPremium = pinned->session().premium();
	const auto blankWasPremium = blank->session().premium();
	auto accountLimitFixtureRestored = false;
	base::weak_ptr<Window::Controller> disposablePrimaryWindowLifetime;
	const auto restoreAccountLimitFixture = [&] {
		if (accountLimitFixtureRestored) {
			return;
		}
		accountLimitFixtureRestored = true;
		if (const auto strong = replacementLifetime.get()) {
			if (strong->sessionExists()) {
				strong->forcedLogOut();
			}
			if (const auto window = app.separateWindowFor(not_null(strong))) {
				app.closeWindow(window);
			}
		}
		if (const auto window = disposablePrimaryWindowLifetime.get()) {
			if (app.separateWindowFor(window->id()) == window) {
				app.closeWindow(window);
			}
		}
		app.domain().activate(stock);
		QCoreApplication::processEvents();
		QCoreApplication::processEvents();
		app.domain().removeRedundantAccounts();
		QCoreApplication::processEvents();
		const auto stockRestored = SetRegressionSessionPremium(
			&stock->session(), selfId, stockWasPremium);
		const auto pinnedRestored = SetRegressionSessionPremium(
			&pinned->session(), selfId, pinnedWasPremium);
		const auto blankRestored = SetRegressionSessionPremium(
			&blank->session(), selfId, blankWasPremium);
		Expects(stockRestored && pinnedRestored && blankRestored);
	};
	const auto restoreAccountLimitFixtureOnExit
		= gsl::finally(restoreAccountLimitFixture);
	if (!replacement->createSession(
			RegressionUser(selfId, true, QString()),
			std::make_unique<Main::SessionSettings>())) {
		std::fprintf(
			stderr,
			"Mini-app open regression: could not create the replacement "
			"session.\n");
		return false;
	}
	const auto disposablePrimaryWindow
		= app.ensureSeparateWindowFor(replacement);
	if (disposablePrimaryWindow) {
		disposablePrimaryWindowLifetime
			= base::make_weak(disposablePrimaryWindow);
	}
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	const auto replacementController
		= disposablePrimaryWindow ? disposablePrimaryWindow->sessionController()
								  : nullptr;
	// The replacement is a live session of this account with its own window
	// registered, established without comparing any destroyed address.
	const auto secondRegistration = replacement->session().windows();
	if (!disposablePrimaryWindow || !replacementController
		|| (secondRegistration.size() != 1)
		|| (*secondRegistration.begin()
			!= not_null<Window::SessionController *>(replacementController))
		|| (app.separateWindowFor(replacement) != disposablePrimaryWindow)
		|| (&replacementController->session() != &replacement->session())) {
		std::fprintf(
			stderr,
			"Mini-app open regression: the replacement session did not take "
			"the window: windows=%d\n",
			static_cast<int>(secondRegistration.size()));
		return false;
	}
	const auto replacementCounters
		= ReadWebViewOpenCounters(&replacement->session());
	if ((replacementCounters.instances != 0)
		|| (replacementCounters.requests != 0)
		|| (replacementCounters.activations != 0)
		|| (replacementCounters.resolves != 0)
		|| (replacementCounters.toasts != 0)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: the replacement session was not "
			"clean at the teardown boundary: instances=%d requests=%d "
			"activations=%d resolves=%d toasts=%d\n",
			replacementCounters.instances, replacementCounters.requests,
			replacementCounters.activations, replacementCounters.resolves,
			replacementCounters.toasts);
		return false;
	}
	// The retained completion of the destroyed session, run against a live
	// peer of the replacement session: its guard fires, and the replacement
	// session sees no access and no side effect.
	const auto replacementBot = replacement->session().data().processUsers(
		MTP_vector<MTPUser>({botUser}));
	if (!replacementBot) {
		std::fprintf(stderr,
					 "Mini-app open regression: no bot peer in the replacement "
					 "session.\n");
		return false;
	}
	retained(not_null<PeerData *>(replacementBot));
	QCoreApplication::processEvents();
	const auto afterRetained = ReadWebViewOpenCounters(&replacement->session());
	if (!WebViewOpenDeltaMatches("retained completion of the destroyed session",
								 replacementCounters, afterRetained, 0, 0, 0, 0,
								 0)) {
		return false;
	}
	// Positive control: the same seam opens on the replacement session,
	// so the zeros above are a refusal and not an inert webview.
	if (!OpenMiniAppByUsername(&replacement->session(),
							   replacementController)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: the replacement session refused a "
			"username open.\n");
		return false;
	}
	replacement->session()
		.attachWebView()
		.completePendingResolveForRegressionTest(
			not_null<PeerData *>(replacementBot));
	QCoreApplication::processEvents();
	const auto replacementOpened
		= ReadWebViewOpenCounters(&replacement->session());
	if (!WebViewOpenDeltaMatches("replacement session opens its own app",
								 afterRetained, replacementOpened, 0, 1, 1, 1,
								 1)) {
		return false;
	}
	replacement->session().attachWebView().cancel();
	replacement->session().attachWebView().closeAll();
	if (!SetRegressionSessionPremium(&stock->session(), selfId, false)
		|| !SetRegressionSessionPremium(&pinned->session(), selfId, false)
		|| !SetRegressionSessionPremium(&blank->session(), selfId, false)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: could not set up the account-limit "
			"fixture.\n");
		return false;
	}
	if (app.domain().maxAccounts() != Main::Domain::kMaxAccounts) {
		std::fprintf(
			stderr,
			"Mini-app open regression: account-limit fixture retained a "
			"premium allowance: max=%d expected=%d.\n",
			app.domain().maxAccounts(), Main::Domain::kMaxAccounts);
		return false;
	}
	app.domain().activate(stock);
	const auto accountsBeforeRedundantCleanup = app.domain().accounts().size();
	app.domain().removeRedundantAccounts();
	const auto accountsAfterRedundantCleanup = app.domain().accounts().size();
	if (accountsAfterRedundantCleanup >= Main::Domain::kPremiumMaxAccounts) {
		std::fprintf(
			stderr,
			"Mini-app open regression: account-limit fixture has no slot for "
			"the overflow account: before=%d after_cleanup=%d max=%d.\n",
			int(accountsBeforeRedundantCleanup),
			int(accountsAfterRedundantCleanup),
			Main::Domain::kPremiumMaxAccounts);
		return false;
	}
	const auto overflowAccount = app.domain().add(MTP::Environment::Production);
	overflowAccount->mtp().stopForServerEnrollment();
	const auto orderedBeforeReplacementLogout = app.domain().orderedAccounts();
	const auto overflowAccountPosition
		= ranges::find(orderedBeforeReplacementLogout, overflowAccount);
	const auto overflowAccountIndex = int(std::distance(
		begin(orderedBeforeReplacementLogout), overflowAccountPosition));
	if ((overflowAccountPosition == end(orderedBeforeReplacementLogout))
		|| (overflowAccountIndex < app.domain().maxAccounts())
		|| overflowAccount->sessionExists()
		|| app.separateWindowFor(overflowAccount)) {
		std::fprintf(
			stderr,
			"Mini-app open regression: account-limit fixture did not place a "
			"sessionless account beyond the limit: accounts=%d max=%d "
			"index=%d session=%d window=%d.\n",
			int(orderedBeforeReplacementLogout.size()),
			app.domain().maxAccounts(), overflowAccountIndex,
			overflowAccount->sessionExists(),
			app.separateWindowFor(overflowAccount) != nullptr);
		return false;
	}
	app.setActivePrimaryWindow(disposablePrimaryWindow);
	if (app.activePrimaryWindow() != disposablePrimaryWindow) {
		std::fprintf(stderr, "Mini-app open regression: disposable primary "
							 "window did not become "
							 "the active primary window.\n");
		return false;
	}
	app.domain().activate(overflowAccount);
	if (&app.domain().active() != overflowAccount.get()) {
		std::fprintf(
			stderr,
			"Mini-app open regression: sessionless account beyond the account "
			"limit did not become active.\n");
		return false;
	}
	replacement->forcedLogOut();
	restoreAccountLimitFixture();
	const auto fixtureControllersSurvived = !stockControllerLifetime.empty()
											&& !pinnedControllerLifetime.empty()
											&& !blankControllerLifetime.empty();
	if (!fixtureControllersSurvived) {
		std::fprintf(
			stderr,
			"Mini-app open regression: account-limit cleanup destroyed an "
			"existing fixture controller: stock=%d pinned=%d blocked=%d.\n",
			!stockControllerLifetime.empty(), !pinnedControllerLifetime.empty(),
			!blankControllerLifetime.empty());
		return false;
	}
	std::fprintf(
		stderr,
		"Mini-app open regression passed: %d entry classes refused on "
		"custom-pinned, blocked-without-pin, and custom-plus-blocked "
		"sessions with the toast as "
		"the only effect, a foreign window open refused, the stock app "
		"kept and activated, the chat opened before the refusal, and every "
		"deferred completion refused after its window or session was "
		"destroyed.\n",
		kRegressionEntryClassCount);
	return true;
}

[[nodiscard]] int FailChatParticipantsRegression(const char *reason) {
	std::fprintf(stderr, "Chat participants regression failed: %s\n", reason);
	return 1;
}

[[nodiscard]] bool BasicGroupAdminRightsMatch(not_null<ChatData *> chat,
											  const char *scenario,
											  bool moderationAllowed) {
	const auto hasAdminRights = chat->hasAdminRights();
	const auto canEditPermissions = chat->canEditPermissions();
	const auto canDeleteMessages = chat->canDeleteMessages();
	const auto canBanMembers = chat->canBanMembers();
	const auto canHaveInviteLink = chat->canHaveInviteLink();
	const auto canAddAdmins = chat->canAddAdmins();
	const auto matches = (hasAdminRights == moderationAllowed)
						 && (canEditPermissions == moderationAllowed)
						 && (canDeleteMessages == moderationAllowed)
						 && (canBanMembers == moderationAllowed)
						 && (canHaveInviteLink == moderationAllowed)
						 && !canAddAdmins;
	if (!matches) {
		std::fprintf(
			stderr,
			"Basic-group admin rights mismatch: scenario=%s "
			"hasAdminRights=%d canEditPermissions=%d canDeleteMessages=%d "
			"canBanMembers=%d canHaveInviteLink=%d canAddAdmins=%d\n",
			scenario, hasAdminRights, canEditPermissions, canDeleteMessages,
			canBanMembers, canHaveInviteLink, canAddAdmins);
	}
	return matches;
}

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
[[nodiscard]] ChatAdminRights OverbroadBasicGroupAdminRightsForRegression() {
	using Flag = ChatAdminRight;
	return Flag::Other | Flag::ChangeInfo | Flag::DeleteMessages
		   | Flag::BanUsers | Flag::InviteByLinkOrAdd | Flag::PinMessages
		   | Flag::ManageCall;
}

[[nodiscard]] HistoryItem *
AddTranslationRegressionMessage(not_null<Main::Session *> session,
								not_null<ChannelData *> channel, MsgId id,
								bool rich) {
	const auto data = MTP_message(
		MTP_flags(MTPDmessage::Flag::f_from_id | MTPDmessage::Flag::f_post),
		MTP_int(id), peerToMTP(session->userPeerId()),
		MTPint(),	 // from_boosts_applied
		MTPstring(), // from_rank
		peerToMTP(channel->id),
		MTPPeer(), // saved_peer_id
		MTPMessageFwdHeader(),
		MTP_long(0), // via_bot_id
		MTPlong(),	 // via_business_bot_id
		MTPPeer(),	 // guestchat_via_from
		MTPMessageReplyHeader(),
		MTP_int(1), // date
		MTP_string(rich ? u"rich page summary"_q : u"bonjour tout le monde"_q),
		MTP_messageMediaEmpty(), MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>(),
		MTP_int(0), // views
		MTP_int(0), // forwards
		MTPMessageReplies(),
		MTP_int(0), // edit_date
		MTPstring(), MTPlong(), MTPMessageReactions(),
		MTPVector<MTPRestrictionReason>(),
		MTP_int(0), // ttl_period
		MTPint(),	// quick_reply_shortcut_id
		MTPlong(),	// effect
		MTPFactCheck(),
		MTPint(),  // report_delivery_until_date
		MTPlong(), // paid_message_stars
		MTPSuggestedPost(),
		MTPint(),	 // schedule_repeat_period
		MTPstring(), // summary_from_language
		MTPRichMessage());
	auto item = session->data().addNewMessage(data, MessageFlags(),
											  NewMessageType::Existing);
	if (item && rich) {
		item->setRichPage(std::make_shared<Iv::RichPage>());
	}
	return item;
}

[[nodiscard]] MTPChat TranslationRegressionChannel(ChannelId id,
												   uint64 accessHash,
												   const QString &title) {
	using Flag = MTPDchannel::Flag;
	return MTP_channel(
		MTP_flags(Flag::f_creator | Flag::f_broadcast | Flag::f_access_hash
				  | Flag::f_autotranslation),
		MTP_long(id.bare), MTP_long(accessHash), MTP_string(title), MTPstring(),
		MTP_chatPhotoEmpty(), MTP_int(1), MTPVector<MTPRestrictionReason>(),
		MTPChatAdminRights(), MTPChatBannedRights(), MTPChatBannedRights(),
		MTPint(), MTPVector<MTPUsername>(), MTPRecentStory(), MTPPeerColor(),
		MTPPeerColor(), MTPEmojiStatus(), MTPint(), MTPint(), MTPlong(),
		MTPlong(), MTPlong(), MTPlong());
}

[[nodiscard]] MTPDchannelFull TranslationRegressionChannelFull(ChannelId id) {
	const auto notifySettings = MTP_peerNotifySettings(
		MTP_flags(MTPDpeerNotifySettings::Flags()), MTP_boolFalse(),
		MTP_boolFalse(), MTP_int(0), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault(),
		MTP_boolFalse(), MTP_boolFalse(), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault());
	return MTPDchannelFull(
		MTP_flags(MTPDchannelFull::Flags()), MTP_long(id.bare),
		MTP_string(QString()), MTPint(), MTPint(), MTPint(), MTPint(), MTPint(),
		MTP_int(0), MTP_int(0), MTP_int(0), MTP_photoEmpty(MTP_long(0)),
		notifySettings, MTPExportedChatInvite(), MTP_vector<MTPBotInfo>(0),
		MTPlong(), MTPint(), MTPint(), MTPStickerSet(), MTPint(), MTPint(),
		MTPlong(), MTPChannelLocation(), MTPint(), MTPint(), MTPint(),
		MTP_int(0), MTPInputGroupCall(), MTPint(), MTP_vector<MTPstring>(0),
		MTPPeer(), MTPstring(), MTPint(), MTP_vector<MTPlong>(0), MTPPeer(),
		MTP_chatReactionsNone(), MTPint(), MTPPeerStories(), MTPWallPaper(),
		MTPint(), MTPint(), MTPStickerSet(), MTPBotVerification(), MTPint(),
		MTPlong(), MTPProfileTab(), MTPlong());
}

[[nodiscard]] bool RunTranslationControlsLifecycleRegression(
	not_null<Window::SessionController *> stockController,
	not_null<Window::SessionController *> customController) {
	auto &settings = Core::App().settings();
	const auto previousTranslateChat = settings.translateChatEnabled();
	const auto previousTranslateButton = settings.translateButtonEnabled();
	const auto previousPlatformTranslate = settings.usePlatformTranslation();
	const auto previousTranslateTo = settings.translateTo();
	const auto previousSkipLanguages = settings.skipTranslationLanguages();
	const auto restoreSettings = gsl::finally([&] {
		settings.setTranslateChatEnabled(previousTranslateChat);
		settings.setTranslateButtonEnabled(previousTranslateButton);
		settings.setUsePlatformTranslation(previousPlatformTranslate);
		settings.setTranslateTo(previousTranslateTo);
		settings.setSkipTranslationLanguages(previousSkipLanguages);
	});
	const auto target = LanguageId::FromName(Lang::DefaultLanguageId());
	const auto offered = LanguageId::FromName(u"French"_q);
	if (!target.known() || !offered.known()) {
		std::fprintf(stderr, "Translation controls regression failed: language "
							 "fixtures are unavailable.\n");
		return false;
	}
	settings.setTranslateChatEnabled(true);
	settings.setTranslateButtonEnabled(true);
	settings.setUsePlatformTranslation(false);
	settings.setTranslateTo(target);
	settings.setSkipTranslationLanguages({offered});

	auto &stockSession = stockController->session();
	auto &customSession = customController->session();
	const auto customProviderWithPlatformOff
		= Ui::TranslateProviderChoiceForSession(&customSession);
	const auto stockProviderWithPlatformOff
		= Ui::TranslateProviderChoiceForSession(&stockSession);
	settings.setUsePlatformTranslation(true);
	const auto stockProviderWithPlatformOn
		= Ui::TranslateProviderChoiceForSession(&stockSession);
	const auto customProviderAfterStockChange
		= Ui::TranslateProviderChoiceForSession(&customSession);
	settings.setUsePlatformTranslation(false);
	const auto customProviderAfterPreferenceReset
		= Ui::TranslateProviderChoiceForSession(&customSession);
	const auto stockProviderAfterCustom
		= Ui::TranslateProviderChoiceForSession(&stockSession);
	if (customProviderWithPlatformOff != customProviderAfterStockChange
		|| customProviderWithPlatformOff != customProviderAfterPreferenceReset
		|| stockProviderWithPlatformOff
			   == Ui::details::TranslateProviderChoice::Unavailable
		|| stockProviderWithPlatformOn
			   == Ui::details::TranslateProviderChoice::Unavailable
		|| stockProviderAfterCustom
			   == Ui::details::TranslateProviderChoice::Unavailable
		|| customProviderWithPlatformOff
			   == Ui::details::TranslateProviderChoice::MTProto) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: provider choice leaked "
			"the stock window preference into the custom session.\n");
		return false;
	}
	const auto text = tr::marked(u"Доброго дня"_q);
	const auto customHasProvider
		= (customProviderWithPlatformOff
		   != Ui::details::TranslateProviderChoice::Unavailable);
	const auto customPlainHidden = Ui::SkipTranslate(&customSession, text);
	const auto customRichHidden = Ui::SkipTranslate(&customSession, text, true);
	const auto stockPlainHidden = Ui::SkipTranslate(&stockSession, text);
	if ((customProviderWithPlatformOff
			 == Ui::details::TranslateProviderChoice::Unavailable
		 && !customPlainHidden)
		|| (customHasProvider && customPlainHidden)
		|| customProviderWithPlatformOff
			   == Ui::details::TranslateProviderChoice::MTProto
		|| !customRichHidden || stockPlainHidden) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: custom translation "
			"actions were exposed.\n");
		return false;
	}
	auto localFailure = false;
	if (customProviderWithPlatformOff
		== Ui::details::TranslateProviderChoice::Unavailable) {
		auto provider = Ui::CreateTranslateProvider(&customSession);
		provider->request(Ui::TranslateProviderRequest{.text = text}, target,
						  [&](Ui::TranslateProviderResult result) {
							  localFailure
								  = !result.text
									&& (result.error
										== Ui::TranslateProviderError::Unknown);
						  });
		if (!localFailure) {
			std::fprintf(stderr,
						 "Translation controls regression failed: stale custom "
						 "translation did not fail locally.\n");
			return false;
		}
	}
	std::fprintf(
		stderr,
		"Translation action routing: custom_provider=%d custom_hidden=%d "
		"custom_rich_hidden=%d local_failure=%d stock_provider=%d "
		"stock_hidden=%d.\n",
		int(customProviderWithPlatformOff), customPlainHidden, customRichHidden,
		localFailure, int(stockProviderWithPlatformOff), stockPlainHidden);
	stockSession.data().processChat(TranslationRegressionChannel(
		ChannelId(1151), 115100, u"Stock channel"_q));
	customSession.data().processChat(TranslationRegressionChannel(
		ChannelId(1152), 115100, u"Custom channel"_q));
	const auto stockChannel = stockSession.data().channel(ChannelId(1151));
	const auto customChannel = customSession.data().channel(ChannelId(1152));
	Data::ApplyChannelUpdate(stockChannel,
							 TranslationRegressionChannelFull(ChannelId(1151)));
	Data::ApplyChannelUpdate(customChannel,
							 TranslationRegressionChannelFull(ChannelId(1152)));

	const auto openEditBox
		= [](not_null<Window::SessionController *> controller,
			 not_null<ChannelData *> channel) {
			  return controller->window().show(
				  object_ptr<EditPeerInfoBox>(controller->widget().get(),
											  controller, channel),
				  Ui::LayerOption::KeepOther, anim::type::normal);
		  };
	ResetTranslationRpcCountsForRegressionTest();
	auto customEditBox = openEditBox(customController, customChannel);
	QCoreApplication::processEvents();
	if (!customEditBox
		|| customEditBox->autoTranslateControlPresentForRegressionTest()) {
		std::fprintf(stderr, "Translation controls regression failed: custom "
							 "channel exposed Auto-translate.\n");
		return false;
	}
	const auto renamedChannel = u"Renamed custom channel"_q;
	auto channelSaveRequests = ChannelSaveRequestCapture{
		.instance = &customController->session().mtp(),
	};
	const auto restoreChannelSaveCapture
		= gsl::finally([previous = std::exchange(gChannelSaveRequestCapture,
												 &channelSaveRequests)] {
			  gChannelSaveRequestCapture = previous;
		  });
	customEditBox->saveRenameForRegressionTest(renamedChannel);
	if (!customEditBox || customChannel->name() != u"Custom channel"_q) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: custom channel rename "
			"completed before its server response.\n");
		return false;
	}
	const auto expectedChannel
		= MTP_inputChannel(MTP_long(1152), MTP_long(115100));
	if (!ReplyToChannelSaveRequestForRegressionTest(
			channelSaveRequests, 0,
			MTPchannels_DeactivateAllUsernames(expectedChannel),
			MTP_boolTrue())) {
		return false;
	}
	using ChannelFlag = MTPDchannel::Flag;
	const auto renamedChat = MTP_channel(
		MTP_flags(ChannelFlag::f_creator | ChannelFlag::f_broadcast
				  | ChannelFlag::f_access_hash
				  | ChannelFlag::f_autotranslation),
		MTP_long(1152), MTP_long(115100), MTP_string(renamedChannel),
		MTPstring(), MTP_chatPhotoEmpty(), MTP_int(1),
		MTPVector<MTPRestrictionReason>(), MTPChatAdminRights(),
		MTPChatBannedRights(), MTPChatBannedRights(), MTPint(),
		MTPVector<MTPUsername>(), MTPRecentStory(), MTPPeerColor(),
		MTPPeerColor(), MTPEmojiStatus(), MTPint(), MTPint(), MTPlong(),
		MTPlong(), MTPlong(), MTPlong());
	const auto renameReply = MTP_updates(
		MTP_vector<MTPUpdate>(), MTP_vector<MTPUser>(),
		MTP_vector<MTPChat>({renamedChat}), MTP_int(1), MTP_int(0));
	if (!ReplyToChannelSaveRequestForRegressionTest(
			channelSaveRequests, 1,
			MTPchannels_EditTitle(expectedChannel, MTP_string(renamedChannel)),
			renameReply)) {
		return false;
	}
	const auto saveCompleted
		= WaitForRegressionCondition([&] { return !customEditBox; });
	const auto namePersisted = (customChannel->name() == renamedChannel);
	const auto toggles = GetTranslationRpcCountsForRegressionTest()
							 .channelAutoTranslationToggle;
	if (!saveCompleted || !namePersisted
		|| channelSaveRequests.requests.size() != 2 || toggles != 0) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: custom channel Save "
			"completed=%d persisted=%d requests=%zu toggle RPCs=%d.\n",
			saveCompleted, namePersisted, channelSaveRequests.requests.size(),
			toggles);
		return false;
	}
	customEditBox = openEditBox(customController, customChannel);
	QCoreApplication::processEvents();
	if (!customEditBox
		|| customEditBox->titleForRegressionTest() != renamedChannel
		|| customEditBox->autoTranslateControlPresentForRegressionTest()) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: reopening the saved "
			"custom channel lost its name or exposed Auto-translate.\n");
		return false;
	}
	customEditBox->saveAutoTranslateForRegressionTest(false);
	if (GetTranslationRpcCountsForRegressionTest().channelAutoTranslationToggle
			!= 0
		|| channelSaveRequests.requests.size() != 2) {
		std::fprintf(stderr,
					 "Translation controls regression failed: reopened custom "
					 "channel attempted an Auto-translate toggle.\n");
		return false;
	}
	customController->hideLayer(anim::type::instant);

	ResetTranslationRpcCountsForRegressionTest();
	auto stockEditBox = openEditBox(stockController, stockChannel);
	QCoreApplication::processEvents();
	if (!stockEditBox
		|| !stockEditBox->autoTranslateControlPresentForRegressionTest()) {
		std::fprintf(stderr, "Translation controls regression failed: stock "
							 "channel lost Auto-translate.\n");
		return false;
	}
	stockEditBox->saveAutoTranslateForRegressionTest(false);
	if (GetTranslationRpcCountsForRegressionTest().channelAutoTranslationToggle
		!= 1) {
		std::fprintf(
			stderr, "Translation controls regression failed: stock channel did "
					"not attempt its Auto-translate toggle.\n");
		return false;
	}
	stockController->hideLayer(anim::type::instant);

	const auto openLanguageBox
		= [](not_null<Window::SessionController *> controller,
			 const QString &highlightId) {
			  if (!highlightId.isEmpty()) {
				  controller->setHighlightControlId(highlightId);
			  }
			  return controller->window().show(
				  object_ptr<LanguageBox>(controller->widget().get(),
										  controller, highlightId),
				  Ui::LayerOption::KeepOther, anim::type::instant);
		  };
	const auto stockHasPlatformProvider
		= Platform::IsTranslateProviderAvailable();
	const auto settingsSkipLanguages = settings.skipTranslationLanguages();
	auto customLanguageBox
		= openLanguageBox(customController, u"language/show-button"_q);
	QCoreApplication::processEvents();
	const auto customHighlightConsumed
		= customLanguageBox && WaitForRegressionCondition([&] {
			  return customController->highlightControlId().isEmpty();
		  });
	if (!customLanguageBox || !customHighlightConsumed
		|| customLanguageBox->translateButtonRowPresentForRegressionTest()
			   != customHasProvider
		|| customLanguageBox->doNotTranslateRowPresentForRegressionTest()
			   != customHasProvider
		|| customLanguageBox->platformTranslationRowPresentForRegressionTest()
		|| customLanguageBox->translationAboutPresentForRegressionTest()
			   != customHasProvider
		|| customLanguageBox->platformPackNotePresentForRegressionTest()
			   != (customProviderWithPlatformOff
					   == Ui::details::TranslateProviderChoice::Platform
				   && Platform::IsMac())
		|| customLanguageBox->translateChatsRowPresentForRegressionTest()
		|| !customController->highlightControlId().isEmpty()) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: custom Language settings "
			"box=%d highlight_consumed=%d highlight_pending=%d "
			"button=%d/%d skip=%d/%d platform=%d about=%d/%d "
			"pack_note=%d/%d chats=%d.\n",
			bool(customLanguageBox), customHighlightConsumed,
			!customController->highlightControlId().isEmpty(),
			customLanguageBox
				? customLanguageBox
					  ->translateButtonRowPresentForRegressionTest()
				: false,
			customHasProvider,
			customLanguageBox
				? customLanguageBox->doNotTranslateRowPresentForRegressionTest()
				: false,
			customHasProvider,
			customLanguageBox
				? customLanguageBox
					  ->platformTranslationRowPresentForRegressionTest()
				: false,
			customLanguageBox
				? customLanguageBox->translationAboutPresentForRegressionTest()
				: false,
			customHasProvider,
			customLanguageBox
				? customLanguageBox->platformPackNotePresentForRegressionTest()
				: false,
			(customProviderWithPlatformOff
				 == Ui::details::TranslateProviderChoice::Platform
			 && Platform::IsMac()),
			customLanguageBox
				? customLanguageBox->translateChatsRowPresentForRegressionTest()
				: false);
		return false;
	}
	customController->hideLayer(anim::type::instant);
	for (const auto &link :
		 {u"language/show-button"_q, u"language/translate-chats"_q,
		  u"language/do-not-translate"_q}) {
		auto linkBox = openLanguageBox(customController, link);
		QCoreApplication::processEvents();
		const auto highlightConsumed
			= linkBox && WaitForRegressionCondition([&] {
				  return customController->highlightControlId().isEmpty();
			  });
		if (!linkBox || !highlightConsumed) {
			std::fprintf(
				stderr, "Translation controls regression failed: Language link "
						"left an unsupported highlight pending.\n");
			return false;
		}
		customController->hideLayer(anim::type::instant);
	}
	auto stockLanguageBox = openLanguageBox(stockController, QString());
	QCoreApplication::processEvents();
	if (!stockLanguageBox
		|| !stockLanguageBox->translateButtonRowPresentForRegressionTest()
		|| !stockLanguageBox->doNotTranslateRowPresentForRegressionTest()
		|| !stockLanguageBox->translationAboutPresentForRegressionTest()
		|| (stockLanguageBox->platformTranslationRowPresentForRegressionTest()
			!= stockHasPlatformProvider)
		|| (stockLanguageBox->platformPackNotePresentForRegressionTest()
			!= (stockHasPlatformProvider && Platform::IsMac()))
		|| !stockLanguageBox->translateChatsRowPresentForRegressionTest()) {
		std::fprintf(stderr, "Translation controls regression failed: stock "
							 "Language settings lost supported rows.\n");
		return false;
	}
	stockController->hideLayer(anim::type::instant);
	if (!settings.translateButtonEnabled() || settings.usePlatformTranslation()
		|| settings.translateChatEnabled() != true
		|| settings.skipTranslationLanguages() != settingsSkipLanguages) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: displaying Language "
			"settings wrote shared translation preferences.\n");
		return false;
	}

	const auto stockLoaded = stockChannel->isLoaded();
	const auto stockServerSupported = stockSession.serverTranslationSupported();
	const auto stockNetworkAllowed
		= stockSession.mtp().isServerEnrollmentNetworkAllowed();
	const auto stockCreator = stockChannel->amCreator();
	const auto stockBroadcast = stockChannel->isBroadcast();
	const auto stockAutoTranslation = stockChannel->autoTranslation();
	const auto stockTranslationEnabled
		= (stockChannel->translationFlag()
		   == PeerData::TranslationFlag::Enabled);
	const auto customLoaded = customChannel->isLoaded();
	const auto customServerSupported
		= customSession.serverTranslationSupported();
	const auto customNetworkAllowed
		= customSession.mtp().isServerEnrollmentNetworkAllowed();
	const auto customCreator = customChannel->amCreator();
	const auto customBroadcast = customChannel->isBroadcast();
	const auto customAutoTranslation = customChannel->autoTranslation();
	const auto customTranslationEnabled
		= (customChannel->translationFlag()
		   == PeerData::TranslationFlag::Enabled);
	std::fprintf(
		stderr,
		"Translation controls precondition: stock loaded=%d "
		"server_supported=%d network_allowed=%d creator=%d broadcast=%d "
		"auto_translation=%d translation_enabled=%d; custom loaded=%d "
		"server_supported=%d network_allowed=%d creator=%d broadcast=%d "
		"auto_translation=%d translation_enabled=%d.\n",
		stockLoaded, stockServerSupported, stockNetworkAllowed, stockCreator,
		stockBroadcast, stockAutoTranslation, stockTranslationEnabled,
		customLoaded, customServerSupported, customNetworkAllowed,
		customCreator, customBroadcast, customAutoTranslation,
		customTranslationEnabled);
	if (!stockLoaded || !stockServerSupported || stockNetworkAllowed
		|| !stockCreator || !stockBroadcast || !stockAutoTranslation
		|| !stockTranslationEnabled || !customLoaded || customServerSupported
		|| customNetworkAllowed || !customCreator || !customBroadcast
		|| !customAutoTranslation || !customTranslationEnabled) {
		return false;
	}

	const auto stockHistory
		= stockController->session().data().history(stockChannel);
	const auto customHistory
		= customController->session().data().history(customChannel);
	customHistory->translateOfferFrom(offered);
	{
		const auto customTracker = HistoryView::TranslateTracker(customHistory);
		if (customTracker.trackingLanguageForRegressionTest()) {
			std::fprintf(stderr,
						 "Translation controls regression failed: custom "
						 "session started automatic translation tracking.\n");
			return false;
		}
		HistoryView::TranslateBar bar(customController->widget().get(),
									  customController, customHistory);
		bar.finishAnimating();
		if (bar.shouldBeShownForRegressionTest()) {
			std::fprintf(stderr,
						 "Translation controls regression failed: custom "
						 "session showed the automatic translation bar.\n");
			return false;
		}
	}
	{
		const auto stockTracker = HistoryView::TranslateTracker(stockHistory);
		if (!stockTracker.trackingLanguageForRegressionTest()) {
			std::fprintf(stderr,
						 "Translation controls regression failed: stock "
						 "session stopped automatic translation tracking.\n");
			return false;
		}
		stockHistory->translateTo(LanguageId());
		stockHistory->translateOfferFrom(LanguageId());
		HistoryView::TranslateBar bar(stockController->widget().get(),
									  stockController, stockHistory);
		bar.resizeToWidth(500);
		bar.finishAnimating();
		if (bar.shouldBeShownForRegressionTest()
			|| bar.controlsCreatedForRegressionTest()) {
			std::fprintf(stderr,
						 "Translation controls regression failed: "
						 "the hidden bar eagerly created its controls.\n");
			return false;
		}
		stockHistory->translateOfferFrom(offered);
		const auto shown = WaitForRegressionCondition(
			[&] {
				return bar.shouldBeShownForRegressionTest()
					   && bar.controlsCreatedForRegressionTest();
			},
			1000);
		bar.finishAnimating();
		if (!shown || (bar.contentWidthForRegressionTest() != 500)) {
			std::fprintf(stderr,
						 "Translation controls regression failed: stock "
						 "session lost its automatic translation bar.\n");
			return false;
		}
		HistoryView::TranslateBar initiallyVisible(
			stockController->widget().get(), stockController, stockHistory);
		if (!initiallyVisible.shouldBeShownForRegressionTest()
			|| !initiallyVisible.controlsCreatedForRegressionTest()) {
			return false;
		}
		const auto originalTranslation = stockHistory->translatedTo();
		bar.clickForRegressionTest();
		const auto toggled = WaitForRegressionCondition(
			[&] { return stockHistory->translatedTo() != originalTranslation; },
			1000);
		bar.clickForRegressionTest();
		const auto restored = WaitForRegressionCondition(
			[&] { return stockHistory->translatedTo() == originalTranslation; },
			1000);
		if (!toggled || !restored) {
			return false;
		}
	}
	const auto stockTextItem = AddTranslationRegressionMessage(
		&stockController->session(), stockChannel, MsgId(7101), false);
	const auto stockRichItem = AddTranslationRegressionMessage(
		&stockController->session(), stockChannel, MsgId(7102), true);
	const auto customTextItem = AddTranslationRegressionMessage(
		&customController->session(), customChannel, MsgId(7201), false);
	const auto customRichItem = AddTranslationRegressionMessage(
		&customController->session(), customChannel, MsgId(7202), true);
	if (!stockTextItem || !stockRichItem || !customTextItem
		|| !customRichItem) {
		std::fprintf(stderr,
					 "Translation controls regression failed: translation "
					 "message fixtures were not created.\n");
		return false;
	}
	const auto stockTextRegistered
		= (stockSession.data().message(stockTextItem->fullId())
		   == stockTextItem);
	const auto stockRichRegistered
		= (stockSession.data().message(stockRichItem->fullId())
		   == stockRichItem);
	const auto customTextRegistered
		= (customSession.data().message(customTextItem->fullId())
		   == customTextItem);
	const auto customRichRegistered
		= (customSession.data().message(customRichItem->fullId())
		   == customRichItem);
	if (!stockTextRegistered || !stockRichRegistered || !customTextRegistered
		|| !customRichRegistered) {
		std::fprintf(stderr, "Translation controls regression failed: "
							 "synthetic message fixtures "
							 "were not registered for message lookup.\n");
		return false;
	}
	auto customAdminLogProvider
		= Ui::details::TranslateProviderChoice::Unavailable;
	auto customAdminLogRichTranslateVisible = true;
	{
		auto &translateUrl
			= base::options::lookup<QString>("translate-url-template");
		const auto previousTranslateUrl = translateUrl.value();
		const auto restoreTranslateUrl
			= gsl::finally([&] { translateUrl.set(previousTranslateUrl); });
		translateUrl.set(u"https://translation.example/?q=%q"_q);
		customAdminLogProvider
			= Ui::TranslateProviderChoiceForSession(&customSession);
		customAdminLogRichTranslateVisible
			= AdminLog::ShouldShowTranslateAction(customRichItem);
	}
	if (customAdminLogProvider != Ui::details::TranslateProviderChoice::Url
		|| !customRichItem->richPage() || customAdminLogRichTranslateVisible) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: admin-log rich action "
			"visibility did not match (provider=%d visible=%d).\n",
			int(customAdminLogProvider), customAdminLogRichTranslateVisible);
		return false;
	}
	auto staleRichBox = customController->show(
		Box(Ui::TranslateBox, customRichItem->history()->peer,
			customRichItem->id, customRichItem->originalText(), false),
		Ui::LayerOption::KeepOther, anim::type::normal);
	if (!WaitForRegressionCondition([&] { return !staleRichBox; })) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: a stale custom rich "
			"translation action did not close locally.\n");
		return false;
	}

	gTranslationRpcRoleForRegressionTest
		= TranslationRpcRoleForRegressionTest::Custom;
	ResetTranslationRpcCountsForRegressionTest();
	{
		HistoryView::TranslateTracker textTracker(customHistory);
		textTracker.requestTextForRegressionTest(customTextItem, target);
		HistoryView::TranslateTracker richTracker(customHistory);
		richTracker.requestRichForRegressionTest(customRichItem, target);
	}
	const auto customRpcs = GetTranslationRpcCountsForRegressionTest();
	if (customRpcs.text != 0 || customRpcs.rich != 0) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: custom session sent "
			"translation RPCs (text=%d rich=%d).\n",
			customRpcs.text, customRpcs.rich);
		return false;
	}
	std::fprintf(stderr,
				 "Translation controls custom requests: text=%d rich=%d.\n",
				 customRpcs.text, customRpcs.rich);
	gTranslationRpcRoleForRegressionTest
		= TranslationRpcRoleForRegressionTest::Stock;
	ResetTranslationRpcCountsForRegressionTest();
	{
		HistoryView::TranslateTracker textTracker(stockHistory);
		textTracker.requestTextForRegressionTest(stockTextItem, target);
		HistoryView::TranslateTracker richTracker(stockHistory);
		richTracker.requestRichForRegressionTest(stockRichItem, target);
	}
	const auto stockRpcs = GetTranslationRpcCountsForRegressionTest();
	if (stockRpcs.text != 1 || stockRpcs.rich != 1) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: stock translation "
			"RPCs were not sent (text=%d rich=%d).\n",
			stockRpcs.text, stockRpcs.rich);
		return false;
	}
	std::fprintf(stderr,
				 "Translation controls stock requests: text=%d rich=%d.\n",
				 stockRpcs.text, stockRpcs.rich);
	const auto barrier = WaitForMainQueueBarrierForRegressionTest(1000)
						 == MainQueueBarrierResult::Completed;
	const auto stockAfterBarrier = GetTranslationRpcCountsForRegressionTest();
	const auto stockNetworkAllowedAfter
		= stockSession.mtp().isServerEnrollmentNetworkAllowed();
	const auto customNetworkAllowedAfter
		= customSession.mtp().isServerEnrollmentNetworkAllowed();
	const auto customCountsUnchanged
		= (gCustomTranslationRpcCounts.text == customRpcs.text)
		  && (gCustomTranslationRpcCounts.rich == customRpcs.rich);
	const auto stockRoleCountsUnchanged
		= (gStockTranslationRpcCounts.text == stockRpcs.text)
		  && (gStockTranslationRpcCounts.rich == stockRpcs.rich);
	const auto stockCountsUnchanged
		= (stockAfterBarrier.text == stockRpcs.text)
		  && (stockAfterBarrier.rich == stockRpcs.rich);
	if (!barrier || !customCountsUnchanged || !stockRoleCountsUnchanged
		|| !stockCountsUnchanged || stockNetworkAllowedAfter
		|| customNetworkAllowedAfter) {
		std::fprintf(
			stderr,
			"Translation controls regression failed: barrier=%d custom "
			"text=%d rich=%d stock text=%d rich=%d network_allowed "
			"stock=%d custom=%d.\n",
			barrier, gCustomTranslationRpcCounts.text,
			gCustomTranslationRpcCounts.rich, gStockTranslationRpcCounts.text,
			gStockTranslationRpcCounts.rich, stockNetworkAllowedAfter,
			customNetworkAllowedAfter);
		return false;
	}
	std::fprintf(
		stderr,
		"Translation controls counts unchanged after 1000 ms main-queue "
		"barrier: custom text=%d rich=%d; stock text=%d rich=%d; "
		"network_allowed stock=%d custom=%d.\n",
		gCustomTranslationRpcCounts.text, gCustomTranslationRpcCounts.rich,
		gStockTranslationRpcCounts.text, gStockTranslationRpcCounts.rich,
		stockNetworkAllowedAfter, customNetworkAllowedAfter);
	gTranslationRpcRoleForRegressionTest
		= TranslationRpcRoleForRegressionTest::None;
	std::fprintf(
		stderr,
		"Translation controls regression passed: custom action gates followed "
		"session provider availability, rich actions stayed hidden, stale "
		"actions failed locally, Language links skipped absent rows without "
		"writing preferences, automatic chat translation stayed off, and "
		"stock controls and RPCs remained enabled.\n");
	return true;
}

[[nodiscard]] bool RunManageControlsLifecycleRegression(
	not_null<Window::SessionController *> stockController,
	not_null<Window::SessionController *> customController) {
	const auto stockChannel
		= stockController->session().data().channel(ChannelId(1161));
	const auto customChannel
		= customController->session().data().channel(ChannelId(1162));
	const auto configureChannel
		= [](not_null<ChannelData *> channel, const QString &name) {
			  channel->setAccessHash(channel->id.value * 100);
			  channel->setName(name, QString());
			  channel->setFlags(ChannelDataFlag::Creator
								| ChannelDataFlag::Broadcast);
		  };
	configureChannel(stockChannel, u"Stock manage channel"_q);
	configureChannel(customChannel, u"Custom manage channel"_q);
	const auto stockGroup
		= stockController->session().data().chat(ChatId(1163));
	const auto customGroup
		= customController->session().data().chat(ChatId(1164));
	stockGroup->setName(u"Stock manage group"_q);
	stockGroup->setFlags(ChatDataFlag::Creator);
	customGroup->setName(u"Custom manage group"_q);
	customGroup->setFlags(ChatDataFlag::Creator);
	const auto customDiscussion
		= customController->session().data().channel(ChannelId(1165));
	customDiscussion->setAccessHash(customDiscussion->id.value * 100);
	customDiscussion->setName(u"Custom discussion group"_q, QString());
	customDiscussion->setFlags(ChannelDataFlag::Creator
							   | ChannelDataFlag::Megagroup);
	const auto stockChannelPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*stockChannel));
	const auto customChannelPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*customChannel));
	const auto stockGroupPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*stockGroup));
	const auto customGroupPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*customGroup));

	const auto openManageBox
		= [](not_null<Window::SessionController *> controller,
			 not_null<PeerData *> peer) {
			  return controller->window().show(
				  object_ptr<EditPeerInfoBox>(controller->widget().get(),
											  controller, peer),
				  Ui::LayerOption::KeepOther, anim::type::normal);
		  };
	const auto channelRowsMatch
		= [&](EditPeerInfoBox *box, bool paidSupported) {
			  const auto rows = box->manageRowsForRegressionTest();
			  return rows.directMessages == paidSupported
					 && rows.reactions == paidSupported
					 && rows.appearance == paidSupported;
		  };
	for (const auto customFirst : {false, true}) {
		const auto firstController
			= customFirst ? customController : stockController;
		const auto secondController
			= customFirst ? stockController : customController;
		const auto firstPeer
			= customFirst ? customChannelPeer : stockChannelPeer;
		const auto secondPeer
			= customFirst ? stockChannelPeer : customChannelPeer;
		auto firstBox = openManageBox(firstController, firstPeer);
		QCoreApplication::processEvents();
		if (!firstBox || !channelRowsMatch(firstBox.get(), !customFirst)) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: case=channel_visibility_"
				"first_custom=%d.\n",
				customFirst);
			return false;
		}
		auto secondBox = openManageBox(secondController, secondPeer);
		QCoreApplication::processEvents();
		if (!secondBox || !channelRowsMatch(secondBox.get(), customFirst)) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: case=channel_visibility_"
				"second_custom=%d.\n",
				!customFirst);
			return false;
		}
		firstController->hideLayer(anim::type::instant);
		secondController->hideLayer(anim::type::instant);
	}
	std::fprintf(
		stderr,
		"Manage controls regression passed: cases=channel_visibility_"
		"separate_windows_stock_then_custom,channel_visibility_separate_"
		"windows_custom_then_stock\n");

	auto stockGroupBox = openManageBox(stockController, stockGroupPeer);
	auto customGroupBox = openManageBox(customController, customGroupPeer);
	QCoreApplication::processEvents();
	if (!stockGroupBox || !customGroupBox
		|| !stockGroupBox->manageRowsForRegressionTest().reactions
		|| customGroupBox->manageRowsForRegressionTest().reactions) {
		std::fprintf(stderr,
					 "Manage controls regression failed: case=group_reactions_"
					 "separate_windows.\n");
		return false;
	}
	stockController->hideLayer(anim::type::instant);
	customController->hideLayer(anim::type::instant);
	std::fprintf(
		stderr,
		"Manage controls regression passed: case=group_reactions_separate_"
		"windows.\n");
	{
		auto customStageBox
			= openManageBox(customController, customChannelPeer);
		if (!customStageBox
			|| customStageBox->manageRowsForRegressionTest().directMessages) {
			std::fprintf(stderr, "Manage controls regression failed: custom "
								 "paid row was present "
								 "for the stale-price save.\n");
			return false;
		}
		ChannelSaveRequestCapture capture{
			.instance = &customController->session().mtp(),
		};
		const auto restoreCapture = gsl::finally(
			[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
				gChannelSaveRequestCapture = previous;
			});
		customStageBox->saveDirectMessagesPriceStageForRegressionTest(42);
		if (!capture.requests.empty()) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: stale hidden price sent "
				"a paid request.\n");
			return false;
		}
		customController->hideLayer(anim::type::instant);
	}
	std::fprintf(stderr,
				 "Manage controls regression passed: case=custom_save_stage_"
				 "ignores_stale_nonzero_price.\n");

	{
		auto stockSaveBox = openManageBox(stockController, stockChannelPeer);
		if (!stockSaveBox
			|| !stockSaveBox->manageRowsForRegressionTest().directMessages) {
			std::fprintf(stderr, "Manage controls regression failed: stock "
								 "paid row was hidden.\n");
			return false;
		}
		ChannelSaveRequestCapture capture{
			.instance = &stockController->session().mtp(),
		};
		const auto restoreCapture = gsl::finally(
			[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
				gChannelSaveRequestCapture = previous;
			});
		stockSaveBox->saveDirectMessagesPriceForRegressionTest(42);
		const auto stockInput = stockChannel->inputChannel();
		if (!ReplyToChannelSaveRequestForRegressionTest(
				capture, 0, MTPchannels_DeactivateAllUsernames(stockInput),
				MTP_boolTrue())) {
			return false;
		}
		using PriceFlag = MTPchannels_UpdatePaidMessagesPrice::Flag;
		if (!FailChannelSaveRequestForRegressionTest(
				capture, 1,
				MTPchannels_UpdatePaidMessagesPrice(
					MTP_flags(PriceFlag::f_broadcast_messages_allowed),
					stockInput, MTP_long(42)),
				u"CHAT_NOT_MODIFIED"_q)) {
			return false;
		}
		if (!WaitForRegressionCondition([&] { return !stockSaveBox; })) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: stock price save did not "
				"finish.\n");
			return false;
		}
	}
	std::fprintf(stderr,
				 "Manage controls regression passed: case=stock_direct_message_"
				 "price_save.\n");

	const auto savedTitle = u"Manage saved title"_q;
	const auto savedDescription = u"Manage saved description"_q;
	{
		auto customSaveBox = openManageBox(customController, customChannelPeer);
		if (!customSaveBox) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: custom save box did not "
				"open.\n");
			return false;
		}
		ChannelSaveRequestCapture capture{
			.instance = &customController->session().mtp(),
		};
		const auto restoreCapture = gsl::finally(
			[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
				gChannelSaveRequestCapture = previous;
			});
		customSaveBox->saveManageChangesForRegressionTest(
			savedTitle, savedDescription, customDiscussion, 42);
		const auto customInput = customChannel->inputChannel();
		if (!ReplyToChannelSaveRequestForRegressionTest(
				capture, 0, MTPchannels_DeactivateAllUsernames(customInput),
				MTP_boolTrue())) {
			return false;
		}
		if (!ReplyToChannelSaveRequestForRegressionTest(
				capture, 1,
				MTPchannels_SetDiscussionGroup(
					customInput, customDiscussion->inputChannel()),
				MTP_boolTrue())) {
			return false;
		}
		using ChannelFlag = MTPDchannel::Flag;
		const auto titleUpdateChannel = MTP_channel(
			MTP_flags(ChannelFlag::f_creator | ChannelFlag::f_broadcast
					  | ChannelFlag::f_access_hash),
			MTP_long(customChannel->id.value),
			MTP_long(customChannel->id.value * 100), MTP_string(savedTitle),
			MTPstring(), MTP_chatPhotoEmpty(), MTP_int(1),
			MTPVector<MTPRestrictionReason>(), MTPChatAdminRights(),
			MTPChatBannedRights(), MTPChatBannedRights(), MTPint(),
			MTPVector<MTPUsername>(), MTPRecentStory(), MTPPeerColor(),
			MTPPeerColor(), MTPEmojiStatus(), MTPint(), MTPint(), MTPlong(),
			MTPlong(), MTPlong(), MTPlong());
		const auto titleReply = MTP_updates(
			MTP_vector<MTPUpdate>(), MTP_vector<MTPUser>(),
			MTP_vector<MTPChat>({titleUpdateChannel}), MTP_int(1), MTP_int(0));
		if (!ReplyToChannelSaveRequestForRegressionTest(
				capture, 2,
				MTPchannels_EditTitle(customInput, MTP_string(savedTitle)),
				titleReply)) {
			return false;
		}
		if (!ReplyToChannelSaveRequestForRegressionTest(
				capture, 3,
				MTPmessages_EditChatAbout(customChannel->input(),
										  MTP_string(savedDescription)),
				MTP_boolTrue())) {
			return false;
		}
		if (!WaitForRegressionCondition([&] { return !customSaveBox; })
			|| capture.requests.size() != 4
			|| customChannel->name() != savedTitle
			|| customChannel->about() != savedDescription
			|| customChannel->discussionLink() != &*customDiscussion) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: custom supported edits "
				"did not save cleanly without a paid price request.\n");
			return false;
		}
	}
	auto reopenedCustomBox = openManageBox(customController, customChannelPeer);
	QCoreApplication::processEvents();
	if (!reopenedCustomBox || !channelRowsMatch(reopenedCustomBox.get(), false)
		|| reopenedCustomBox->titleForRegressionTest() != savedTitle
		|| reopenedCustomBox->descriptionForRegressionTest()
			   != savedDescription) {
		std::fprintf(
			stderr,
			"Manage controls regression failed: custom saved values did not "
			"reopen with paid rows hidden.\n");
		return false;
	}
	customController->hideLayer(anim::type::instant);
	std::fprintf(
		stderr, "Manage controls regression passed: case=custom_hidden_nonzero_"
				"price_omitted_title_description_link_saved.\n");

	{
		auto customErrorBox
			= openManageBox(customController, customChannelPeer);
		if (!customErrorBox) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: custom error box did not "
				"open.\n");
			return false;
		}
		ChannelSaveRequestCapture capture{
			.instance = &customController->session().mtp(),
		};
		const auto restoreCapture = gsl::finally(
			[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
				gChannelSaveRequestCapture = previous;
			});
		const auto rejectedDescription = u"Rejected description"_q;
		customErrorBox->saveDescriptionForRegressionTest(rejectedDescription,
														 42);
		const auto customInput = customChannel->inputChannel();
		if (!ReplyToChannelSaveRequestForRegressionTest(
				capture, 0, MTPchannels_DeactivateAllUsernames(customInput),
				MTP_boolTrue())) {
			return false;
		}
		if (!FailChannelSaveRequestForRegressionTest(
				capture, 1,
				MTPmessages_EditChatAbout(customChannel->input(),
										  MTP_string(rejectedDescription)),
				u"CHAT_ABOUT_INVALID"_q)) {
			return false;
		}
		QCoreApplication::processEvents();
		if (!customErrorBox
			|| !customErrorBox->descriptionErrorShownForRegressionTest()
			|| capture.requests.size() != 2) {
			std::fprintf(
				stderr,
				"Manage controls regression failed: supported description "
				"error was lost or the box closed.\n");
			return false;
		}
		customController->hideLayer(anim::type::instant);
	}
	std::fprintf(
		stderr, "Manage controls regression passed: case=custom_supported_edit_"
				"error_keeps_box_open.\n");
	return true;
}

// Returns an empty string when every entry is keyboard-selectable and
// accessible, otherwise the first sub-check that failed.
[[nodiscard]] QString
PopupMenuKeyboardAndAccessibilityFailure(Ui::PopupMenu &menu) {
	const auto &actions = menu.actions();
	if (actions.empty()) {
		return u"no-actions"_q;
	} else if (menu.accessibilityFocusPolicy() == Qt::NoFocus) {
		return u"accessibility-focus-policy"_q;
	}
	// The menu is never shown, so it stays wherever it was created. The first
	// keyboard step flushes the inner menu's pending move event, and the menu
	// re-reads the cursor position on every move, so the item under the
	// cursor is selected by mouse before the key selects it. Keep the cursor
	// off the menu.
	menu.move(QCursor::pos() + QPoint(1, 1));
	const auto inner = menu.menu();
	inner->clearSelection();
	auto hasAction = false;
	for (auto i = 0; i != actions.size(); ++i) {
		const auto action = actions[i];
		if (action->isSeparator()) {
			if (!i || (i + 1 == actions.size()) || actions[i - 1]->isSeparator()
				|| actions[i + 1]->isSeparator()) {
				return u"separator-position index=%1"_q.arg(i);
			}
		} else if (action->text().isEmpty()) {
			return u"empty-text index=%1"_q.arg(i);
		} else {
			const auto item = inner->itemForAction(action);
			const auto accessible
				= item ? QAccessible::queryAccessibleInterface(item) : nullptr;
			if (!accessible) {
				return u"accessibility-missing action=\"%1\""_q.arg(
					action->text());
			} else if (accessible->role() != QAccessible::MenuItem) {
				return u"accessibility-role role=%1 action=\"%2\""_q
					.arg(int(accessible->role()))
					.arg(action->text());
			} else if (accessible->text(QAccessible::Name) != action->text()) {
				return u"accessibility-name name=\"%1\" action=\"%2\""_q.arg(
					accessible->text(QAccessible::Name), action->text());
			}
			if (item->isEnabled()) {
				auto down
					= QKeyEvent(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
				QCoreApplication::sendEvent(&menu, &down);
				const auto selected = inner->findSelectedAction();
				if (!selected || selected->action() != action
					|| selected->lastTriggeredSource()
						   != Ui::Menu::TriggeredSource::Keyboard) {
					return u"keyboard-selection action=\"%1\" selected=\"%2\" "
						   "source=%3"_q
							   .arg(action->text(),
									selected ? selected->action()->text()
											 : u"<none>"_q)
							   .arg(selected
										? int(selected->lastTriggeredSource())
										: -1);
				}
				hasAction = true;
			}
		}
	}
	const auto accessible = QAccessible::queryAccessibleInterface(&menu);
	if (!hasAction) {
		return u"keyboard-no-enabled-action"_q;
	} else if (!accessible) {
		return u"accessibility-menu-missing"_q;
	} else if (accessible->role() != QAccessible::PopupMenu) {
		return u"accessibility-menu-role role=%1"_q.arg(
			int(accessible->role()));
	}
	return QString();
}

[[nodiscard]] int PopupMenuDividerCount(const Ui::PopupMenu &menu) {
	const auto actions = menu.actions();
	return int(
		std::count_if(actions.cbegin(), actions.cend(),
					  [](QAction *action) { return action->isSeparator(); }));
}

template <typename Widget>
[[nodiscard]] bool RunScheduledSubmissionForWidget(
	Widget &widget, Main::Session &session, not_null<History *> history,
	bool supported, TimeId scheduled, TimeId repeat, const QString &label) {
	const auto text = u"Scheduled submission "_q + label;
	const auto count = session.scheduledMessages().count(history);
	widget.setDraftTextForRegressionTest(text);
	widget.sendForRegressionTest(Api::SendOptions{
		.scheduled = scheduled,
		.scheduleRepeatPeriod = repeat,
	});
	if (!supported) {
		return (session.scheduledMessages().count(history) == count)
			   && (widget.draftTextForRegressionTest() == text);
	} else if ((session.scheduledMessages().count(history) != count + 1)
			   || !widget.draftTextForRegressionTest().isEmpty()) {
		return false;
	}
	const auto messages = session.scheduledMessages().list(history);
	for (const auto id : messages.ids) {
		const auto item = session.scheduledMessages().lookupItem(id);
		if (item && (item->date() == scheduled)
			&& (item->scheduleRepeatPeriod() == repeat)
			&& (item->originalText().text == text)) {
			return true;
		}
	}
	return false;
}

template <typename Widget>
[[nodiscard]] bool RunOrdinarySubmissionForWidget(Widget &widget,
												  not_null<History *> history,
												  const QString &label) {
	const auto before = history->lastMessage();
	const auto text = u"Ordinary submission "_q + label;
	widget.setDraftTextForRegressionTest(text);
	widget.sendForRegressionTest(Api::SendOptions());
	const auto after = history->lastMessage();
	return after && (after != before) && (after->originalText().text == text)
		   && widget.draftTextForRegressionTest().isEmpty();
}

[[nodiscard]] bool RunScheduledSubmissionLifecycleRegression(
	not_null<Window::SessionController *> controller, bool supported,
	const QString &label) {
	auto &session = controller->session();
	const auto self
		= not_null<PeerData *>(static_cast<PeerData *>(&*session.user()));
	const auto history = session.data().history(self);
	controller->showPeerHistory(self);
	QCoreApplication::processEvents();
	const auto content = controller->content();
	const auto historyWidget = content->historyWidgetForRegressionTest();
	if (!historyWidget || (historyWidget->peer() != self.get())) {
		return false;
	}
	// A chat section needs a replies root or a sublist to list messages.
	// The self chat's own sublist sends into the same history.
	auto chatWidget = std::make_unique<HistoryView::ChatWidget>(
		content.get(), controller,
		HistoryView::ChatViewId{
			.history = history,
			.sublist = session.data().savedMessages().sublist(self),
		});
	const auto tomorrow = base::unixtime::now() + 24 * 60 * 60;
	const auto repeat = TimeId(7 * 24 * 60 * 60);
	const auto regularScheduled = RunScheduledSubmissionForWidget(
		*historyWidget, session, history, supported, tomorrow, 0,
		label + u" history"_q);
	const auto repeatedScheduled = RunScheduledSubmissionForWidget(
		*historyWidget, session, history, supported, tomorrow, repeat,
		label + u" history repeat"_q);
	const auto regularChatScheduled = RunScheduledSubmissionForWidget(
		*chatWidget, session, history, supported, tomorrow, 0,
		label + u" chat section"_q);
	const auto repeatedChatScheduled = RunScheduledSubmissionForWidget(
		*chatWidget, session, history, supported, tomorrow, repeat,
		label + u" chat section repeat"_q);
	const auto ordinaryHistory = RunOrdinarySubmissionForWidget(
		*historyWidget, history, label + u" history"_q);
	const auto ordinaryChat = RunOrdinarySubmissionForWidget(
		*chatWidget, history, label + u" chat section"_q);
	return regularScheduled && repeatedScheduled && regularChatScheduled
		   && repeatedChatScheduled && ordinaryHistory && ordinaryChat;
}

[[nodiscard]] bool RunChatFeatureMenusLifecycleRegression(
	not_null<Window::SessionController *> stockController,
	not_null<Window::SessionController *> customController,
	const QString &activationOrder) {
	struct DividerCounts {
		int history = 0;
		int profile = 0;
		int send = 0;
	};
	const auto checkController = [&](not_null<Window::SessionController *>
										 controller,
									 bool supported, const QString &label,
									 DividerCounts &dividers) {
		auto &session = controller->session();
		session.data().processUsers(MTP_vector<MTPUser>({
			RegressionUser(UserId(2), false, u"2"_q),
		}));
		const auto peer = session.data().peer(peerFromUser(UserId(2)));
		const auto history = session.data().history(peer);
		auto &cloudThemes = session.data().cloudThemes();
		cloudThemes.setChatThemesForRegressionTest({
			Data::CloudTheme{
				.id = 1,
				.emoticon = QString::fromUtf8("\xF0\x9F\x8F\xA0"),
			},
		});
		if (cloudThemes.chatThemes().empty()
			|| !cloudThemes.myGiftThemesReady()) {
			return false;
		}
		controller->showPeerHistory(peer);
		QCoreApplication::processEvents();
		const auto historyWidget
			= controller->content()->historyWidgetForRegressionTest();
		if (!historyWidget || (historyWidget->peer() != peer.get())) {
			return false;
		}
		const auto buildPeerMenu = [&](Dialogs::EntryState::Section section) {
			auto result = std::make_unique<Ui::PopupMenu>(nullptr);
			Window::FillDialogsEntryMenu(
				controller,
				{
					.key = history,
					.section = section,
				},
				Ui::Menu::CreateAddActionCallback(result.get()));
			return result;
		};
		const auto findAction
			= [](const Ui::PopupMenu &menu, const QString &text) -> QAction * {
			for (const auto &action : menu.actions()) {
				if (action->text() == text) {
					return action;
				}
			}
			return nullptr;
		};
		const auto hasSharingAction = [&](const Ui::PopupMenu &menu) {
			return findAction(menu, tr::lng_disable_sharing(tr::now))
				   || findAction(menu, tr::lng_enable_sharing(tr::now));
		};
		auto historyMenu = buildPeerMenu(Dialogs::EntryState::Section::History);
		auto profileMenu = buildPeerMenu(Dialogs::EntryState::Section::Profile);
		dividers.history = PopupMenuDividerCount(*historyMenu);
		dividers.profile = PopupMenuDividerCount(*profileMenu);
		const auto theme
			= findAction(*historyMenu, tr::lng_chat_theme_wallpaper(tr::now));
		const auto historyFailure
			= PopupMenuKeyboardAndAccessibilityFailure(*historyMenu);
		const auto profileFailure
			= PopupMenuKeyboardAndAccessibilityFailure(*profileMenu);
		const auto menusAreNavigable
			= historyFailure.isEmpty() && profileFailure.isEmpty();
		const auto expectedEntries
			= supported ? (theme && hasSharingAction(*historyMenu)
						   && hasSharingAction(*profileMenu))
						: (!theme && !hasSharingAction(*historyMenu)
						   && !hasSharingAction(*profileMenu));
		if (!menusAreNavigable || !expectedEntries) {
			std::fprintf(
				stderr,
				"Chat feature menu regression failed: label=%s supported=%d "
				"keyboard-accessible=%d entries=%d history-menu=%s "
				"profile-menu=%s\n",
				qPrintable(label), supported, menusAreNavigable,
				expectedEntries,
				historyFailure.isEmpty() ? "ok" : qPrintable(historyFailure),
				profileFailure.isEmpty() ? "ok" : qPrintable(profileFailure));
			return false;
		}
		auto sendMenu = std::make_unique<Ui::PopupMenu>(nullptr);
		const auto sendMenuResult = SendMenu::FillSendMenu(
			sendMenu.get(), nullptr, controller->content()->sendMenuDetails(),
			[](SendMenu::Action, SendMenu::Details) {});
		dividers.send = PopupMenuDividerCount(*sendMenu);
		const auto hasSchedule
			= findAction(*sendMenu, tr::lng_schedule_message(tr::now))
			  || findAction(*sendMenu,
							tr::lng_scheduled_send_until_online(tr::now));
		const auto hasSilentSend
			= findAction(*sendMenu, tr::lng_send_silent_message(tr::now));
		const auto sendFailure
			= PopupMenuKeyboardAndAccessibilityFailure(*sendMenu);
		if ((sendMenuResult != SendMenu::FillMenuResult::Prepared)
			|| !sendFailure.isEmpty()
			|| (supported ? !hasSchedule : (hasSchedule || !hasSilentSend))) {
			std::fprintf(stderr,
						 "Chat feature send menu regression failed: label=%s "
						 "supported=%d schedule=%d silent=%d send-menu=%s\n",
						 qPrintable(label), supported, bool(hasSchedule),
						 bool(hasSilentSend),
						 sendFailure.isEmpty() ? "ok"
											   : qPrintable(sendFailure));
			return false;
		}
		if (supported) {
			if (!theme) {
				return false;
			}
			theme->trigger();
			QCoreApplication::processEvents();
			const auto controlsAccessible
				= historyWidget->chatThemeControlsAccessibleForRegressionTest();
			controller->toggleChooseChatTheme(peer, false);
			if (!controlsAccessible) {
				std::fprintf(
					stderr,
					"Chat theme strip regression failed: stock controls were "
					"missing, unfocusable, or inaccessible in %s.\n",
					qPrintable(label));
				return false;
			}
		} else {
			controller->toggleChooseChatTheme(peer);
			QCoreApplication::processEvents();
			if (historyWidget->chatThemeControlsAccessibleForRegressionTest()) {
				std::fprintf(
					stderr,
					"Chat theme strip regression failed: custom controls were "
					"shown in %s.\n",
					qPrintable(label));
				return false;
			}
		}
		return RunScheduledSubmissionLifecycleRegression(
			controller, supported, activationOrder + u" "_q + label);
	};
	const auto stockLabel = u"stock window "_q + activationOrder;
	const auto customLabel = u"custom window "_q + activationOrder;
	auto stockDividerCounts = DividerCounts();
	auto customDividerCounts = DividerCounts();
	if (!checkController(stockController, true, stockLabel, stockDividerCounts)
		|| !checkController(customController, false, customLabel,
							customDividerCounts)) {
		return false;
	} else if (stockDividerCounts.history != customDividerCounts.history
			   || stockDividerCounts.profile != customDividerCounts.profile
			   || stockDividerCounts.send != customDividerCounts.send) {
		std::fprintf(stderr,
					 "Chat feature menu divider regression failed: order=%s "
					 "stock={%d,%d,%d} custom={%d,%d,%d}\n",
					 qPrintable(activationOrder), stockDividerCounts.history,
					 stockDividerCounts.profile, stockDividerCounts.send,
					 customDividerCounts.history, customDividerCounts.profile,
					 customDividerCounts.send);
		return false;
	}
	return true;
}
#endif

[[nodiscard]] bool
WaitForBindingFilesRemovedForRegression(const QStringList &files) {
	return WaitForRegressionCondition([&] {
		return std::none_of(files.begin(), files.end(), [](const auto &path) {
			return QFileInfo::exists(path);
		});
	});
}

[[nodiscard]] bool WaitForSessionSwitchUpdatesForTest(Main::Session &stock,
													  int stockExpected,
													  Main::Session &pinned,
													  int pinnedExpected) {
	return WaitForRegressionCondition([&] {
		return SessionSwitchUpdateCountForTest(
				   stock.updates().onlineUpdateCountsForRegressionTest())
				   == stockExpected
			   && SessionSwitchUpdateCountForTest(
					  pinned.updates().onlineUpdateCountsForRegressionTest())
					  == pinnedExpected;
	});
}

[[nodiscard]] bool WaitForMainQueueBarrier() {
	return WaitForMainQueueBarrierForRegressionTest()
		   == MainQueueBarrierResult::Completed;
}

[[nodiscard]] bool
CallStartEffectsStayedQuiet(const CallStartRegressionSnapshot &snapshot) {
	return !snapshot.permissionRequests && !snapshot.callRpcs
		   && !snapshot.voiceChatLinkJoinAttempts && !snapshot.activations
		   && !snapshot.leavePrompts;
}

[[nodiscard]] bool
RunIncomingCallAnswerRegression(not_null<Main::Account *> account,
								bool supported) {
	const auto user = account->session().data().userLoaded(UserId(2));
	if (!user) {
		return false;
	}
	for (const auto conferenceInvite : {false, true}) {
		ResetCallStartRegressionForTest();
		auto call = CallsInstanceRegressionAccess::
			CreateIncomingCallForAnswerRegression(user, conferenceInvite);
		SetCallStartRegressionInterceptForTest(true);
		call->answer();
		SetCallStartRegressionInterceptForTest(false);
		const auto snapshot = GetCallStartRegressionSnapshotForTest();
		const auto expectedEffects = supported ? 1 : 0;
		const auto expectedState = supported
									   ? Calls::Call::State::ExchangingKeys
									   : Calls::Call::State::Failed;
		if (snapshot.permissionRequests != expectedEffects
			|| snapshot.callRpcs != expectedEffects
			|| snapshot.unavailableToasts.size() != (supported ? 0U : 1U)
			|| (!supported
				&& snapshot.unavailableToasts.front() != &account->session())
			|| call->state() != expectedState) {
			return false;
		}
	}
	return true;
}

void PrepareRegressionChannel(not_null<ChannelData *> channel) {
	channel->setName(u"Regression channel"_q, QString());
	channel->setLoadedStatus(PeerData::LoadedStatus::Normal);
}

[[nodiscard]] bool RunCallsInstanceStartRegression(
	not_null<Main::Account *> account, not_null<Window::Controller *> window,
	not_null<Calls::Call *> stockCall, bool supported) {
	const auto controller = window->sessionController();
	if (!controller || &controller->session() != &account->session()) {
		return false;
	}
	const auto user = account->session().data().userLoaded(UserId(2));
	if (!user) {
		return false;
	}
	auto &calls = Core::App().calls();
	const auto groupCall = calls.currentGroupCall();
	const auto chat = account->session().data().chat(ChatId(1051));
	const auto peer = not_null<PeerData *>(static_cast<PeerData *>(&*chat));
	const auto show = controller->uiShow();
	ResetCallStartRegressionForTest();
	SetCallStartRegressionInterceptForTest(true);
	ReportCallRegressionCheckpoint("direct starts begin");
	calls.startOutgoingCall(user, {});
	ReportCallRegressionCheckpoint("outgoing start returned");
	calls.startOrJoinGroupCall(show, peer, {});
	ReportCallRegressionCheckpoint("group start returned");
	calls.startOrJoinConferenceCall({.show = show});
	ReportCallRegressionCheckpoint("conference start returned");
	calls.showStartWithRtmp(show, peer);
	ReportCallRegressionCheckpoint("RTMP start returned");
	SetCallStartRegressionInterceptForTest(false);
	const auto snapshot = GetCallStartRegressionSnapshotForTest();
	const auto expectedPassed = supported ? std::array<int, 4>{1, 1, 1, 1}
										  : std::array<int, 4>{0, 0, 0, 0};
	const auto correctToastCount
		= snapshot.unavailableToasts.size() == (supported ? 0U : 4U);
	const auto allToastsBelongToAccount = std::all_of(
		begin(snapshot.unavailableToasts), end(snapshot.unavailableToasts),
		[&](const Main::Session *session) {
			return session == &account->session();
		});
	return snapshot.startPassed == expectedPassed && correctToastCount
		   && allToastsBelongToAccount && CallStartEffectsStayedQuiet(snapshot)
		   && calls.currentCall() == stockCall.get()
		   && stockCall->state() == Calls::Call::State::Established
		   && calls.currentGroupCall() == groupCall && !window->isLayerShown();
}

[[nodiscard]] bool
RunOutgoingStartSelectionRegression(not_null<Main::Account *> account,
									not_null<Window::Controller *> window,
									bool supported) {
	const auto controller = window->sessionController();
	if (!controller || &controller->session() != &account->session()) {
		return false;
	}
	const auto user = account->session().data().userLoaded(UserId(2));
	if (!user) {
		return false;
	}
	auto &calls = Core::App().calls();
	const auto current = calls.currentCall();
	const auto group = calls.currentGroupCall();
	ResetCallStartRegressionForTest();
	SetCallStartRegressionInterceptForTest(true);
	ReportCallRegressionCheckpoint("selection outgoing start begin");
	calls.startOutgoingCall(user, {});
	ReportCallRegressionCheckpoint("selection outgoing start returned");
	SetCallStartRegressionInterceptForTest(false);
	const auto snapshot = GetCallStartRegressionSnapshotForTest();
	const auto expectedPassed = supported ? std::array<int, 4>{1, 0, 0, 0}
										  : std::array<int, 4>{0, 0, 0, 0};
	return snapshot.startPassed == expectedPassed
		   && snapshot.unavailableToasts.size() == (supported ? 0U : 1U)
		   && (snapshot.unavailableToasts.empty()
			   || snapshot.unavailableToasts.front() == &account->session())
		   && CallStartEffectsStayedQuiet(snapshot)
		   && calls.currentCall() == current
		   && calls.currentGroupCall() == group;
}

[[nodiscard]] bool RunConferenceLinkPreservesStockCallRegression(
	not_null<Main::Account *> account, not_null<Window::Controller *> window,
	not_null<Calls::Call *> stockCall) {
	const auto controller = window->sessionController();
	if (!controller || &controller->session() != &account->session()
		|| &stockCall->user()->session() == &account->session()) {
		return false;
	}
	const auto context = QVariant::fromValue(ClickHandlerContext{
		.sessionWindow = base::make_weak(controller),
	});
	ResetCallStartRegressionForTest();
	ReportCallRegressionCheckpoint("conference link begin");
	if (!Core::App().openLocalUrl(u"tg://call?slug=regression-conference"_q,
								  context)) {
		return false;
	}
	ReportCallRegressionCheckpoint("conference link returned");
	const auto snapshot = GetCallStartRegressionSnapshotForTest();
	return snapshot.navigationEvents == std::vector<
		SessionNavigationRegressionEvent>{
			SessionNavigationRegressionEvent::FeatureUnavailableToast,
		}
		&& CallStartEffectsStayedQuiet(snapshot)
		&& Core::App().calls().currentCall() == stockCall.get()
		&& stockCall->state() == Calls::Call::State::Established
		&& !window->isLayerShown();
}

[[nodiscard]] bool
RunChannelCallLinkRegression(not_null<Main::Account *> account,
							 not_null<Window::Controller *> window) {
	const auto controller = window->sessionController();
	if (!controller || &controller->session() != &account->session()) {
		return false;
	}
	const auto channelId = ChannelId(2051);
	const auto channel = account->session().data().channel(channelId);
	PrepareRegressionChannel(channel);
	ResetCallStartRegressionForTest();
	ReportCallRegressionCheckpoint("channel call link begin");
	controller->showPeerByLink(Window::PeerByLinkInfo{
		.usernameOrId = channelId,
		.voicechatHash = u"regression-link"_q,
	});
	ReportCallRegressionCheckpoint("channel call link dispatched");
	const auto drained = WaitForMainQueueBarrier();
	QCoreApplication::processEvents();
	ReportCallRegressionCheckpoint("channel call link events processed");
	const auto linkEvents = GetCallStartRegressionSnapshotForTest();
	const auto navigationMatches
		= linkEvents.navigationEvents
		  == std::vector<SessionNavigationRegressionEvent>{
			  SessionNavigationRegressionEvent::ChannelOpened,
			  SessionNavigationRegressionEvent::FeatureUnavailableToast,
		  };
	if (!drained || !navigationMatches
		|| linkEvents.openedPeers
			   != std::vector<const PeerData *>{channel.get()}
		|| controller->content()->peer() != channel.get()
		|| !CallStartEffectsStayedQuiet(linkEvents) || window->isLayerShown()) {
		std::fprintf(
			stderr,
			"Channel call link regression: custom=%d blocked=%d drained=%d "
			"navigation=%d events=%zu opened=%zu peer=%d layer=%d "
			"permissions=%d calls=%d joins=%d activations=%d "
			"leave-prompts=%d\n",
			account->local().hasStoredCustomServer(),
			account->mtp().dcOptions().blocked(), drained, navigationMatches,
			linkEvents.navigationEvents.size(), linkEvents.openedPeers.size(),
			controller->content()->peer() == channel.get(),
			window->isLayerShown(), linkEvents.permissionRequests,
			linkEvents.callRpcs, linkEvents.voiceChatLinkJoinAttempts,
			linkEvents.activations, linkEvents.leavePrompts);
		return false;
	}
	return true;
}

[[nodiscard]] bool
RunCallLinkAndSettingsRegression(not_null<Main::Account *> account,
								 not_null<Window::Controller *> window) {
	const auto controller = window->sessionController();
	if (!controller || &controller->session() != &account->session()
		|| !RunChannelCallLinkRegression(account, window)
		|| !RunTeagramBrandingRegression(controller, "settings smoke")) {
		return false;
	}
	const auto closeSettingsLayer = gsl::finally([&] {
		if (window->isLayerShown()) {
			window->hideSettingsAndLayer(anim::type::instant);
		}
	});
	const auto channel = account->session().data().channel(ChannelId(2051));

	const auto context = QVariant::fromValue(ClickHandlerContext{
		.sessionWindow = base::make_weak(controller),
	});
	const auto showsSettings = [&](Settings::Type expected) {
		const auto wrapped = dynamic_cast<Info::WrapWidget *>(
			controller->activeLayerSection());
		return wrapped
			   && (wrapped->controller()->section().type()
				   == Info::Section::Type::Settings)
			   && (wrapped->controller()->section().settingsType() == expected);
	};
	auto settingLinkNumber = 0;
	for (const auto &url : {
			 u"tg://settings/privacy/calls"_q,
			 u"tg://settings/privacy/calls/never"_q,
			 u"tg://settings/privacy/calls/always"_q,
			 u"tg://settings/privacy/calls/p2p"_q,
			 u"tg://settings/privacy/calls/p2p/never"_q,
			 u"tg://settings/privacy/calls/p2p/always"_q,
			 u"tg://settings/calls/all"_q,
			 u"tg://settings/calls/start-call"_q,
		 }) {
		std::fprintf(stderr,
					 "Call regression checkpoint: setting link %d begin\n",
					 settingLinkNumber);
		std::fflush(stderr);
		ResetCallStartRegressionForTest();
		if (!Core::App().openLocalUrl(url, context)) {
			return false;
		}
		++settingLinkNumber;
		ReportCallRegressionCheckpoint("call setting link returned");
		const auto events = GetCallStartRegressionSnapshotForTest();
		if (events.navigationEvents != std::vector<
				SessionNavigationRegressionEvent>{
					SessionNavigationRegressionEvent::FeatureUnavailableToast,
				}
			|| !CallStartEffectsStayedQuiet(events)
			|| controller->content()->peer() != channel.get()
			|| window->isLayerShown()) {
			return false;
		}
	}

	ResetCallStartRegressionForTest();
	ReportCallRegressionCheckpoint("calls settings begin");
	if (!Core::App().openLocalUrl(u"tg://settings/calls"_q, context)) {
		return false;
	}
	if (!WaitForMainQueueBarrier()) {
		return false;
	}
	QCoreApplication::processEvents();
	ReportCallRegressionCheckpoint("calls settings events processed");
	const auto callsSettingsEvents = GetCallStartRegressionSnapshotForTest();
	const auto callsSettingsShown = showsSettings(Settings::CallsId());
	const auto callsSettingsQuiet
		= callsSettingsEvents.navigationEvents.empty()
		  && CallStartEffectsStayedQuiet(callsSettingsEvents);
	if (!callsSettingsQuiet || !callsSettingsShown) {
		std::fprintf(
			stderr,
			"Call settings link regression: quiet=%d shown=%d layer=%d "
			"navigation=%zu permissions=%d calls=%d joins=%d activations=%d "
			"leave-prompts=%d\n",
			callsSettingsQuiet, callsSettingsShown, window->isLayerShown(),
			callsSettingsEvents.navigationEvents.size(),
			callsSettingsEvents.permissionRequests,
			callsSettingsEvents.callRpcs,
			callsSettingsEvents.voiceChatLinkJoinAttempts,
			callsSettingsEvents.activations, callsSettingsEvents.leavePrompts);
		return false;
	}

	ResetCallStartRegressionForTest();
	ReportCallRegressionCheckpoint("device settings begin");
	if (!Core::App().openLocalUrl(u"tg://settings/devices"_q, context)) {
		return false;
	}
	if (!WaitForMainQueueBarrier()) {
		return false;
	}
	QCoreApplication::processEvents();
	ReportCallRegressionCheckpoint("device settings events processed");
	const auto devicesSettingsEvents = GetCallStartRegressionSnapshotForTest();
	return devicesSettingsEvents.navigationEvents.empty()
		   && CallStartEffectsStayedQuiet(devicesSettingsEvents)
		   && showsSettings(Settings::SessionsId());
}

struct NativeLifecycleResults {
	std::vector<const char *> failures;
	QStringList reported;
	const char *activeCase = nullptr;
	bool summaryReported = false;
	bool asyncPending = false;
	bool finalized = false;
	bool prerequisitesPassed = false;

	void StopActiveCase() {
		if (!activeCase) {
			return;
		}
		std::fprintf(stderr, "native_lifecycle_case=%s result=STOPPED\n",
					 activeCase);
		std::fflush(stderr);
		reported.push_back(QString::fromLatin1(activeCase));
		failures.push_back(activeCase);
		if (std::strcmp(activeCase, "chat-participants-prerequisites") == 0) {
			prerequisitesPassed = false;
		}
		activeCase = nullptr;
	}

	void StartCase(const char *name) {
		if (activeCase && (std::strcmp(activeCase, name) == 0)) {
			return;
		}
		StopActiveCase();
		activeCase = name;
		std::fprintf(stderr, "native_lifecycle_case=%s status=START\n", name);
		std::fflush(stderr);
	}

	void Report(const char *name, bool passed) {
		if (activeCase && (std::strcmp(activeCase, name) != 0)) {
			StopActiveCase();
		}
		if (activeCase) {
			activeCase = nullptr;
		}
		std::fprintf(stderr, "native_lifecycle_case=%s result=%s\n", name,
					 passed ? "PASS" : "FAIL");
		reported.push_back(QString::fromLatin1(name));
		if (!passed) {
			failures.push_back(name);
		}
		if (std::strcmp(name, "chat-participants-prerequisites") == 0) {
			prerequisitesPassed = passed;
		}
	}

	void Skip(const char *name, const char *reason) {
		if (activeCase && (std::strcmp(activeCase, name) == 0)) {
			activeCase = nullptr;
		}
		std::fprintf(stderr, "native_lifecycle_case=%s result=SKIP reason=%s\n",
					 name, reason);
		reported.push_back(QString::fromLatin1(name));
	}

	void SkipUnreported(const char *reason) {
		static constexpr const char *kCases[] = {
			"username-input",
			"teagram-icon-persistence",
			"account-lifecycle-prerequisites",
			"legacy-cleanup-symlink",
			"cache-callback-timeout",
			"account-authorization-lifecycle",
			"chat-participants-prerequisites",
			"cache-concurrent-deletion",
			"calls-instance-start",
			"stock-incoming-call-answer",
			"pinned-incoming-call-answer",
			"stock-blocked-call-policy",
			"pinned-blocked-call-policy",
			"conference-link-call-preservation",
			"call-links-and-settings",
			"call-session-fixtures",
			"admin-window-fixtures",
			"settings-search",
			"session-window-lifecycle",
			"translation-controls",
			"manage-controls",
			"boost-entry-paths",
			"passport-link-refusal",
			"mini-app-open",
			"settings-deep-link",
			"messages-privacy",
			"paid-link",
			"boost-story-menus",
			"chatlist-invite-check",
			"authenticated-cache-file-symlinks",
			"post-open-cache",
			"post-open-media-cache",
			"post-clear-cache",
			"post-clear-media-cache",
			"clear-marker-rewrite-cache",
			"clear-marker-rewrite-media-cache",
			"logout-before-cache-initialization",
			"logout-before-media-cache-initialization",
			"failed-init-cache-access",
			"failed-init-media-cache-access",
			"cold-post-open-cache",
			"cold-post-open-media-cache",
			"cache-access-no-walk",
			"media-cache-access-no-walk",
			"pinned-chat-participants",
			"folder-crud",
			"bio-editor-target",
			"admin-session-identities",
			"stock-basic-group-creator",
			"pinned-basic-group-creator",
			"stock-full-list-admin",
			"stock-full-list-demotion",
			"custom-full-list-admin",
			"stock-live-admin-promotion",
			"stock-live-admin-demotion",
			"custom-live-admin-promotion",
			"custom-live-admin-demotion",
			"pinned-migration-fixture",
			"post-close-window-lifecycle",
			"chat-migration",
			"protected-cache-cleanup",
		};
		for (const auto name : kCases) {
			if (!reported.contains(QString::fromLatin1(name))) {
				Skip(name, reason);
			}
		}
	}

	[[nodiscard]] bool Passed() const { return failures.empty(); }

	void ReportSummary() {
		if (summaryReported) {
			return;
		}
		summaryReported = true;
		std::fprintf(stderr, "native_lifecycle_cases_failed=");
		if (failures.empty()) {
			std::fprintf(stderr, "none\n");
			return;
		}
		for (auto i = 0; i != int(failures.size()); ++i) {
			std::fprintf(stderr, "%s%s", (i == 0) ? "" : ",", failures[i]);
		}
		std::fprintf(stderr, "\n");
	}

	~NativeLifecycleResults() {
		StopActiveCase();
		if (!asyncPending && !finalized) {
			if (!prerequisitesPassed) {
				if (!reported.contains(QString::fromLatin1(
						"chat-participants-prerequisites"))) {
					Report("chat-participants-prerequisites", false);
				}
				SkipUnreported("dependency-chat-participants-prerequisites");
			} else {
				SkipUnreported("dependency-native-lifecycle-incomplete");
			}
		}
		ReportSummary();
	}
};

[[nodiscard]] MTPDocument RegressionReactionDocument(int64 id) {
	return MTP_document(MTP_flags(0), MTP_long(id), MTP_long(0), MTP_bytes(),
						MTP_int(1), MTP_string("application/octet-stream"),
						MTP_long(0), MTP_vector<MTPPhotoSize>(),
						MTPVector<MTPVideoSize>(), MTP_int(0),
						MTP_vector<MTPDocumentAttribute>());
}

[[nodiscard]] MTPDocument RegressionCustomEmojiDocument(int64 id) {
	const auto customEmoji = MTP_documentAttributeCustomEmoji(
		MTP_flags(0), MTP_string(u"🧪"_q),
		MTP_inputStickerSetID(MTP_long(420), MTP_long(0)));
	return MTP_document(MTP_flags(0), MTP_long(id), MTP_long(0), MTP_bytes(),
						MTP_int(1), MTP_string("application/x-tgsticker"),
						MTP_long(0), MTP_vector<MTPPhotoSize>(),
						MTPVector<MTPVideoSize>(), MTP_int(2),
						MTP_vector<MTPDocumentAttribute>({customEmoji}));
}

[[nodiscard]] MTPMessage RegressionCustomEmojiMessage(int messageId,
													  UserId from, PeerId peer,
													  DocumentId documentId) {
	const auto text = u"🧪"_q;
	return MTP_message(
		MTP_flags(MTPDmessage::Flag::f_from_id), MTP_int(messageId),
		peerToMTP(peerFromUser(from)), MTPint(), MTPstring(), peerToMTP(peer),
		MTPPeer(), MTPMessageFwdHeader(), MTP_long(0), MTPlong(), MTPPeer(),
		MTPMessageReplyHeader(), MTP_int(1), MTP_string(text),
		MTP_messageMediaEmpty(), MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>({MTP_messageEntityCustomEmoji(
			MTP_int(0), MTP_int(int(text.size())),
			MTP_long(static_cast<int64>(documentId)))}),
		MTP_int(0), MTP_int(0), MTPMessageReplies(), MTP_int(0), MTPstring(),
		MTPlong(), MTPMessageReactions(), MTPVector<MTPRestrictionReason>(),
		MTP_int(0), MTPint(), MTPlong(), MTPFactCheck(), MTPint(), MTPlong(),
		MTPSuggestedPost(), MTPint(), MTPstring(), MTPRichMessage());
}

[[nodiscard]] MTPAvailableReaction RegressionAvailableReaction(int index) {
	using Flag = MTPDavailableReaction::Flag;
	const auto flags
		= Flag::f_around_animation | (index % 2 ? Flag::f_inactive : Flag());
	const auto id = int64(100'000 + index * 10);
	return MTP_availableReaction(
		MTP_flags(flags), MTP_string(u"👍"_q),
		MTP_string(QString::number(index)), RegressionReactionDocument(id + 0),
		RegressionReactionDocument(id + 1), RegressionReactionDocument(id + 2),
		RegressionReactionDocument(id + 3), RegressionReactionDocument(id + 4),
		RegressionReactionDocument(id + 5), RegressionReactionDocument(id + 6));
}

constexpr auto kMaxMinimizedRestoreNanoseconds = qint64(50'000'000);
constexpr auto kMaxChatSwitchNanoseconds = qint64(50'000'000);

#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
[[nodiscard]] std::optional<qint64> MainThreadCpuTimeNanoseconds() {
	const auto thread = mach_thread_self();
	if (thread == MACH_PORT_NULL) {
		return std::nullopt;
	}
	auto info = thread_basic_info_data_t();
	auto count = mach_msg_type_number_t(THREAD_BASIC_INFO_COUNT);
	const auto infoResult
		= thread_info(thread, THREAD_BASIC_INFO,
					  reinterpret_cast<thread_info_t>(&info), &count);
	const auto releaseResult = mach_port_deallocate(mach_task_self(), thread);
	if (infoResult != KERN_SUCCESS || releaseResult != KERN_SUCCESS) {
		std::fprintf(stderr,
					 "Main thread CPU clock failed: info=%d release=%d.\n",
					 infoResult, releaseResult);
		return std::nullopt;
	}
	const auto userNanoseconds = (qint64(info.user_time.seconds) * 1'000'000
								  + info.user_time.microseconds)
								 * 1'000;
	const auto systemNanoseconds = (qint64(info.system_time.seconds) * 1'000'000
									+ info.system_time.microseconds)
								   * 1'000;
	return userNanoseconds + systemNanoseconds;
}

[[nodiscard]] std::optional<qint64> ProcessCpuTimeNanoseconds() {
	struct TimebaseInfo final {
		kern_return_t result = KERN_FAILURE;
		mach_timebase_info_data_t value = {};
	};
	static const auto timebaseInfo = [] {
		auto result = TimebaseInfo();
		result.result = mach_timebase_info(&result.value);
		return result;
	}();
	auto info = task_absolutetime_info_data_t();
	auto count = mach_msg_type_number_t(TASK_ABSOLUTETIME_INFO_COUNT);
	const auto infoResult
		= task_info(mach_task_self(), TASK_ABSOLUTETIME_INFO,
					reinterpret_cast<task_info_t>(&info), &count);
	if (infoResult != KERN_SUCCESS) {
		std::fprintf(stderr, "Process CPU clock failed: task_info=%d.\n",
					 infoResult);
		return std::nullopt;
	}
	const auto &timebase = timebaseInfo.value;
	if (timebaseInfo.result != KERN_SUCCESS || !timebase.numer
		|| !timebase.denom) {
		std::fprintf(
			stderr,
			"Process CPU clock failed: timebase=%d numer=%u denom=%u.\n",
			timebaseInfo.result, timebase.numer, timebase.denom);
		return std::nullopt;
	}
	if (info.total_user
		> std::numeric_limits<uint64>::max() - info.total_system) {
		return std::nullopt;
	}
	const auto ticks = info.total_user + info.total_system;
	const auto numerator = uint64(timebase.numer);
	const auto denominator = uint64(timebase.denom);
	const auto wholeTicks = ticks / denominator;
	const auto remainingTicks = ticks % denominator;
	const auto maximum = uint64(std::numeric_limits<qint64>::max());
	if (wholeTicks > maximum / numerator) {
		return std::nullopt;
	}
	const auto wholeNanoseconds = wholeTicks * numerator;
	if (remainingTicks > maximum / numerator) {
		return std::nullopt;
	}
	const auto remainingNanoseconds = remainingTicks * numerator / denominator;
	if (remainingNanoseconds > maximum - wholeNanoseconds) {
		return std::nullopt;
	}
	return qint64(wholeNanoseconds + remainingNanoseconds);
}
#else
[[nodiscard]] std::optional<qint64> MainThreadCpuTimeNanoseconds() {
	return std::nullopt;
}

[[nodiscard]] std::optional<qint64> ProcessCpuTimeNanoseconds() {
	return std::nullopt;
}
#endif

constexpr auto kStartupHeartbeatGapThresholdNanoseconds = qint64(100'000'000);
constexpr auto kMaxStartupHeartbeatThreadWorkNanoseconds = qint64(100'000'000);
constexpr auto kMaxStartupHeartbeatProcessWorkNanoseconds = qint64(100'000'000);
constexpr auto kMaxSchedulerProofOtherThreadWorkNanoseconds
	= qint64(20'000'000);
constexpr auto kMaxStartupWatchdogPingSilenceMilliseconds = qint64(100);

[[nodiscard]] std::vector<qint64>
SchedulerSampleOffsetsForDuration(qint64 durationNanoseconds) {
	constexpr auto sampleIntervalNanoseconds = qint64(1'000'000);
	auto result = std::vector<qint64>();
	auto i = std::size_t(0);
	for (auto offset = qint64(0); offset < durationNanoseconds;
		 offset += sampleIntervalNanoseconds, ++i) {
		const auto phase = i % 32;
		const auto jitterSteps = phase <= 16 ? phase : 32 - phase;
		const auto jitter = qint64(jitterSteps) * 250'000;
		result.push_back(offset + jitter);
	}
	return result;
}

struct MainThreadWorkInterval final {
	QDateTime startedAt;
	qint64 durationNanoseconds = 0;
	qint64 mainThreadWorkNanoseconds = -1;
	qint64 processWorkNanoseconds = -1;
	QString label;
	qint64 startedAtSteadyNanoseconds = -1;
	qint64 mainThreadCpuEndNanoseconds = -1;
};

struct CorroboratedStartupStall final {
	MainThreadWorkInterval interval;
	QDateTime heartbeatGapStartedAt;
	Core::UiStallWatchdog::StallEvidence evidence;
};

[[nodiscard]] bool HasValidStallEvidenceTimestamp(
	const Core::UiStallWatchdog::StallEvidence &evidence) {
	return QDateTime::fromString(evidence.startedAt, Qt::ISODateWithMs)
			   .isValid()
		   && (evidence.durationMilliseconds > 0);
}

[[nodiscard]] int CountMalformedStallEvidenceRecords(
	const std::vector<Core::UiStallWatchdog::StallEvidence> &records) {
	auto result = 0;
	for (const auto &record : records) {
		result += !HasValidStallEvidenceTimestamp(record);
	}
	return result;
}

[[nodiscard]] std::optional<Core::UiStallWatchdog::StallEvidence>
FindMatchingMainThreadWorkEvidence(
	const MainThreadWorkInterval &interval,
	const std::vector<Core::UiStallWatchdog::StallEvidence> &evidence,
	qint64 minimumDurationNanoseconds,
	qint64 maximumUnmatchedMilliseconds = 50) {
	if (!interval.startedAt.isValid()
		|| (interval.durationNanoseconds < minimumDurationNanoseconds)) {
		return std::nullopt;
	}
	const auto gapStartMilliseconds = interval.startedAt.toMSecsSinceEpoch();
	const auto gapDurationMilliseconds
		= (interval.durationNanoseconds + 999'999) / 1'000'000;
	const auto gapEndMilliseconds
		= gapStartMilliseconds + gapDurationMilliseconds;
	auto bestOverlapMilliseconds = qint64(0);
	auto result = std::optional<Core::UiStallWatchdog::StallEvidence>();
	for (const auto &candidate : evidence) {
		if (!HasValidStallEvidenceTimestamp(candidate)) {
			continue;
		}
		const auto start
			= QDateTime::fromString(candidate.startedAt, Qt::ISODateWithMs);
		const auto evidenceStartMilliseconds = start.toMSecsSinceEpoch();
		const auto evidenceEndMilliseconds
			= evidenceStartMilliseconds + candidate.durationMilliseconds;
		const auto overlapMilliseconds = std::max(
			qint64(0),
			std::min(gapEndMilliseconds, evidenceEndMilliseconds)
				- std::max(gapStartMilliseconds, evidenceStartMilliseconds));
		if (overlapMilliseconds > bestOverlapMilliseconds) {
			bestOverlapMilliseconds = overlapMilliseconds;
			result = candidate;
		}
	}
	if (!result
		|| (bestOverlapMilliseconds
			< std::max(qint64(1), gapDurationMilliseconds
									  - maximumUnmatchedMilliseconds))) {
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] std::optional<std::vector<qint64>>
SchedulerSampleOffsetsForInterval(
	const MainThreadWorkInterval &interval,
	const std::optional<Core::UiStallWatchdog::StallEvidence> &evidence);

[[nodiscard]] bool MainThreadWorkIntervalHasSchedulerProof(
	const MainThreadWorkInterval &interval, const QString &schedulerTrace,
	const std::vector<qint64> &sampleOffsetsNanoseconds,
	bool processCpuClockAvailable, qint64 minimumDurationNanoseconds,
	qint64 maximumMainThreadWorkNanoseconds,
	qint64 maximumOtherThreadWorkNanoseconds) {
	if (!interval.startedAt.isValid()
		|| (interval.durationNanoseconds < minimumDurationNanoseconds)
		|| !processCpuClockAvailable || (interval.mainThreadWorkNanoseconds < 0)
		|| (interval.mainThreadWorkNanoseconds
			>= maximumMainThreadWorkNanoseconds)
		|| (interval.processWorkNanoseconds < 0)
		|| (interval.processWorkNanoseconds
			> kMaxStartupHeartbeatProcessWorkNanoseconds)
		|| (interval.processWorkNanoseconds
			< interval.mainThreadWorkNanoseconds)
		|| (interval.processWorkNanoseconds - interval.mainThreadWorkNanoseconds
			> maximumOtherThreadWorkNanoseconds)) {
		return false;
	}
	return Core::UiStallWatchdog::SchedulerTraceProvesRunnableForDuration(
		schedulerTrace, sampleOffsetsNanoseconds, interval.durationNanoseconds);
}

[[nodiscard]] bool MainThreadWorkIntervalHasSchedulerProof(
	const MainThreadWorkInterval &interval,
	const std::optional<Core::UiStallWatchdog::StallEvidence> &evidence,
	qint64 minimumDurationNanoseconds, qint64 maximumMainThreadWorkNanoseconds,
	qint64 maximumOtherThreadWorkNanoseconds) {
	if (!evidence) {
		return false;
	}
	const auto sampleOffsets
		= SchedulerSampleOffsetsForInterval(interval, evidence);
	return sampleOffsets
		   && MainThreadWorkIntervalHasSchedulerProof(
			   interval, evidence->schedulerTrace, *sampleOffsets, true,
			   minimumDurationNanoseconds, maximumMainThreadWorkNanoseconds,
			   maximumOtherThreadWorkNanoseconds);
}

[[nodiscard]] std::optional<std::vector<qint64>>
SchedulerSampleOffsetsForInterval(
	const MainThreadWorkInterval &interval,
	const std::optional<Core::UiStallWatchdog::StallEvidence> &evidence) {
	if (!interval.startedAt.isValid() || !evidence) {
		return std::nullopt;
	}
	const auto evidenceStartedAt
		= QDateTime::fromString(evidence->startedAt, Qt::ISODateWithMs);
	if (!evidenceStartedAt.isValid()) {
		return std::nullopt;
	}
	constexpr auto kNanosecondsPerMillisecond = qint64(1'000'000);
	auto sampleOffsetNanoseconds = qint64(0);
	if ((interval.startedAtSteadyNanoseconds >= 0)
		&& (evidence->postedAtSteadyNanoseconds > 0)) {
		sampleOffsetNanoseconds = evidence->postedAtSteadyNanoseconds
								  - interval.startedAtSteadyNanoseconds;
	} else {
		const auto sampleOffsetMilliseconds
			= interval.startedAt.msecsTo(evidenceStartedAt);
		if ((sampleOffsetMilliseconds
			 > std::numeric_limits<qint64>::max() / kNanosecondsPerMillisecond)
			|| (sampleOffsetMilliseconds < std::numeric_limits<qint64>::min()
											   / kNanosecondsPerMillisecond)) {
			return std::nullopt;
		}
		sampleOffsetNanoseconds
			= sampleOffsetMilliseconds * kNanosecondsPerMillisecond;
	}
	auto rebasedSampleOffsetsNanoseconds = std::vector<qint64>();
	rebasedSampleOffsetsNanoseconds.reserve(
		evidence->schedulerSampleOffsetsNanoseconds.size());
	for (const auto offset : evidence->schedulerSampleOffsetsNanoseconds) {
		if (offset < 0) {
			return std::nullopt;
		} else if ((sampleOffsetNanoseconds > 0)
				   && (offset > std::numeric_limits<qint64>::max()
									- sampleOffsetNanoseconds)) {
			return std::nullopt;
		} else if ((sampleOffsetNanoseconds < 0)
				   && (offset < std::numeric_limits<qint64>::min()
									- sampleOffsetNanoseconds)) {
			return std::nullopt;
		}
		rebasedSampleOffsetsNanoseconds.push_back(offset
												  + sampleOffsetNanoseconds);
	}
	return rebasedSampleOffsetsNanoseconds;
}

struct SchedulerBoundarySample final {
	char state = '?';
	qint64 distanceNanoseconds = -1;
};

struct SchedulerTraceWindow final {
	QString trace;
	std::vector<qint64> sampleOffsetsNanoseconds;
	std::vector<qint64> sampleMainThreadCpuNanoseconds;
	bool capturePending = false;
	std::optional<SchedulerBoundarySample> before;
	std::optional<SchedulerBoundarySample> after;
	qint64 mainThreadCpuEndNanoseconds = -1;
};

[[nodiscard]] SchedulerTraceWindow
MarkSchedulerTraceCapturePending(SchedulerTraceWindow samples) {
	samples.capturePending = true;
	return samples;
}

[[nodiscard]] SchedulerTraceWindow SchedulerTraceForInterval(
	const MainThreadWorkInterval &interval,
	const std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>
		&acknowledgements) {
	if ((interval.startedAtSteadyNanoseconds <= 0)
		|| (interval.durationNanoseconds < 0)
		|| (interval.durationNanoseconds
			> std::numeric_limits<qint64>::max()
				  - interval.startedAtSteadyNanoseconds)) {
		return {};
	}
	const auto start = interval.startedAtSteadyNanoseconds;
	const auto windowEnd = start + interval.durationNanoseconds;
	auto acknowledgementReachedWindowEnd = false;
	auto capturePending = false;
	struct TraceSample final {
		qint64 offset = 0;
		QChar state;
		qint64 mainThreadCpuNanoseconds = -1;
	};
	auto samples = std::vector<TraceSample>();
	for (const auto &acknowledgement : acknowledgements) {
		const auto postedAt = acknowledgement.postedAtSteadyNanoseconds;
		const auto acknowledgedAt = acknowledgement.acknowledgedAtNanoseconds;
		if ((postedAt <= 0) || (acknowledgedAt <= 0) || (acknowledgedAt < start)
			|| (postedAt > windowEnd)) {
			continue;
		}
		acknowledgementReachedWindowEnd
			= acknowledgementReachedWindowEnd || (acknowledgedAt >= windowEnd);
		capturePending
			= capturePending || !acknowledgement.schedulerTraceComplete;
		if (acknowledgement.schedulerTrace.isEmpty()
			|| (acknowledgement.schedulerTrace == u"none"_q)
			|| (acknowledgement.schedulerTrace.size()
				!= qsizetype(acknowledgement.schedulerSampleOffsetsNanoseconds
								 .size()))) {
			continue;
		}
		for (auto i = std::size_t(0);
			 i != acknowledgement.schedulerSampleOffsetsNanoseconds.size();
			 ++i) {
			const auto offset
				= acknowledgement.schedulerSampleOffsetsNanoseconds[i];
			if ((offset < 0)
				|| (offset > std::numeric_limits<qint64>::max() - postedAt)) {
				return {};
			}
			const auto sampleAt = postedAt + offset;
			if ((sampleAt >= start) && (sampleAt <= windowEnd)) {
				samples.push_back({
					.offset = sampleAt - start,
					.state = acknowledgement.schedulerTrace[qsizetype(i)],
					.mainThreadCpuNanoseconds
					= acknowledgement.schedulerSampleMainThreadCpuNanoseconds
								  .size()
							  == acknowledgement
									 .schedulerSampleOffsetsNanoseconds.size()
						  ? acknowledgement
								.schedulerSampleMainThreadCpuNanoseconds[i]
						  : -1,
				});
			}
		}
	}
	std::sort(begin(samples), end(samples),
			  [](const auto &a, const auto &b) { return a.offset < b.offset; });
	auto result = SchedulerTraceWindow();
	result.mainThreadCpuEndNanoseconds = interval.mainThreadCpuEndNanoseconds;
	result.trace.reserve(qsizetype(samples.size()));
	result.sampleOffsetsNanoseconds.reserve(samples.size());
	result.sampleMainThreadCpuNanoseconds.reserve(samples.size());
	for (const auto &sample : samples) {
		result.trace.push_back(sample.state);
		result.sampleOffsetsNanoseconds.push_back(sample.offset);
		result.sampleMainThreadCpuNanoseconds.push_back(
			sample.mainThreadCpuNanoseconds);
	}
	result.capturePending = capturePending || !acknowledgementReachedWindowEnd;
	return result;
}

[[nodiscard]] SchedulerTraceWindow SchedulerTraceForInterval(
	const MainThreadWorkInterval &interval,
	const std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>
		&samples) {
	if ((interval.startedAtSteadyNanoseconds <= 0)
		|| (interval.durationNanoseconds < 0)
		|| (interval.durationNanoseconds
			> std::numeric_limits<qint64>::max()
				  - interval.startedAtSteadyNanoseconds)) {
		return {};
	}
	const auto start = interval.startedAtSteadyNanoseconds;
	const auto windowEnd = start + interval.durationNanoseconds;
	auto result = SchedulerTraceWindow();
	result.mainThreadCpuEndNanoseconds = interval.mainThreadCpuEndNanoseconds;
	struct TraceSample final {
		qint64 offset = 0;
		QChar state;
		qint64 mainThreadCpuNanoseconds = -1;
	};
	auto samplesInWindow = std::vector<TraceSample>();
	auto latestSampleAt = qint64(0);
	for (const auto &sample : samples) {
		if (sample.sampledAtSteadyNanoseconds <= 0) {
			return {};
		}
		latestSampleAt
			= std::max(latestSampleAt, sample.sampledAtSteadyNanoseconds);
		if (sample.sampledAtSteadyNanoseconds < start) {
			const auto distance = start - sample.sampledAtSteadyNanoseconds;
			if (!result.before
				|| (distance < result.before->distanceNanoseconds)) {
				result.before = SchedulerBoundarySample{sample.state, distance};
			}
		} else if (sample.sampledAtSteadyNanoseconds > windowEnd) {
			const auto distance = sample.sampledAtSteadyNanoseconds - windowEnd;
			if (!result.after
				|| (distance < result.after->distanceNanoseconds)) {
				result.after = SchedulerBoundarySample{sample.state, distance};
			}
		} else {
			samplesInWindow.push_back({
				.offset = sample.sampledAtSteadyNanoseconds - start,
				.state = QChar(sample.state),
				.mainThreadCpuNanoseconds = sample.mainThreadCpuNanoseconds,
			});
		}
	}
	std::sort(begin(samplesInWindow), end(samplesInWindow),
			  [](const auto &a, const auto &b) { return a.offset < b.offset; });
	result.trace.reserve(qsizetype(samplesInWindow.size()));
	result.sampleOffsetsNanoseconds.reserve(samplesInWindow.size());
	result.sampleMainThreadCpuNanoseconds.reserve(samplesInWindow.size());
	for (const auto &sample : samplesInWindow) {
		result.trace.push_back(sample.state);
		result.sampleOffsetsNanoseconds.push_back(sample.offset);
		result.sampleMainThreadCpuNanoseconds.push_back(
			sample.mainThreadCpuNanoseconds);
	}
	result.capturePending = (latestSampleAt < windowEnd);
	return result;
}

[[nodiscard]] SchedulerTraceWindow SchedulerTraceForInterval(
	const MainThreadWorkInterval &interval,
	const Core::UiStallWatchdog::StallEvidence &evidence) {
	if ((evidence.postedAtSteadyNanoseconds <= 0)
		|| (evidence.durationNanoseconds <= 0)
		|| evidence.schedulerTrace.isEmpty()
		|| (evidence.schedulerTrace == u"none"_q)
		|| (evidence.schedulerTrace.size()
			!= qsizetype(evidence.schedulerSampleOffsetsNanoseconds.size()))) {
		return {};
	}
	auto samples
		= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>();
	samples.reserve(evidence.schedulerSampleOffsetsNanoseconds.size());
	for (auto i = std::size_t(0);
		 i != evidence.schedulerSampleOffsetsNanoseconds.size(); ++i) {
		const auto offset = evidence.schedulerSampleOffsetsNanoseconds[i];
		if ((offset < 0) || (offset > evidence.durationNanoseconds)
			|| (offset > std::numeric_limits<qint64>::max()
							 - evidence.postedAtSteadyNanoseconds)) {
			return {};
		}
		samples.push_back({
			.sampledAtSteadyNanoseconds
			= evidence.postedAtSteadyNanoseconds + offset,
			.state = evidence.schedulerTrace[qsizetype(i)].toLatin1(),
			.mainThreadCpuNanoseconds
			= (evidence.schedulerSampleMainThreadCpuNanoseconds.size()
			   == evidence.schedulerSampleOffsetsNanoseconds.size())
				  ? evidence.schedulerSampleMainThreadCpuNanoseconds[i]
				  : -1,
		});
	}
	return SchedulerTraceForInterval(interval, samples);
}

[[nodiscard]] bool AllMainThreadWorkIntervalsHaveSchedulerProof(
	const std::vector<MainThreadWorkInterval> &intervals,
	const std::vector<std::optional<Core::UiStallWatchdog::StallEvidence>>
		&evidence,
	bool processCpuClockAvailable, qint64 minimumDurationNanoseconds,
	qint64 maximumMainThreadWorkNanoseconds,
	qint64 maximumOtherThreadWorkNanoseconds) {
	if (intervals.empty()) {
		return true;
	} else if (!processCpuClockAvailable
			   || (intervals.size() != evidence.size())) {
		return false;
	}
	auto matchedEvidenceStarts = std::set<QString>();
	for (auto i = 0U; i != intervals.size(); ++i) {
		if (!MainThreadWorkIntervalHasSchedulerProof(
				intervals[i], evidence[i], minimumDurationNanoseconds,
				maximumMainThreadWorkNanoseconds,
				maximumOtherThreadWorkNanoseconds)
			|| !matchedEvidenceStarts.insert(evidence[i]->startedAt).second) {
			return false;
		}
	}
	return true;
}

struct SchedulerEvidenceDiagnostics final {
	int skippedEvidenceRecords = 0;
	int unmatchedCallbacks = 0;
	int callbacksWithoutProof = 0;
	QString callbackNamesWithoutProof;
};

[[nodiscard]] SchedulerEvidenceDiagnostics BuildSchedulerEvidenceDiagnostics(
	const std::vector<Core::UiStallWatchdog::StallEvidence> &records,
	const std::vector<MainThreadWorkInterval> &intervals,
	const std::vector<std::optional<Core::UiStallWatchdog::StallEvidence>>
		&matches,
	qint64 minimumDurationNanoseconds, qint64 maximumMainThreadWorkNanoseconds,
	qint64 maximumOtherThreadWorkNanoseconds) {
	auto result = SchedulerEvidenceDiagnostics();
	for (const auto &record : records) {
		result.skippedEvidenceRecords
			+= !HasValidStallEvidenceTimestamp(record);
	}
	auto matchedEvidenceStarts = std::set<QString>();
	for (auto i = 0U; i != intervals.size(); ++i) {
		const auto matching = (i < matches.size()) ? matches[i] : std::nullopt;
		if (!matching) {
			++result.unmatchedCallbacks;
		}
		auto hasProof = matching
						&& MainThreadWorkIntervalHasSchedulerProof(
							intervals[i], matching, minimumDurationNanoseconds,
							maximumMainThreadWorkNanoseconds,
							maximumOtherThreadWorkNanoseconds);
		if (hasProof
			&& !matchedEvidenceStarts.insert(matching->startedAt).second) {
			hasProof = false;
		}
		if (!hasProof) {
			++result.callbacksWithoutProof;
			if (!result.callbackNamesWithoutProof.isEmpty()) {
				result.callbackNamesWithoutProof += u", "_q;
			}
			result.callbackNamesWithoutProof += intervals[i].label.isEmpty()
													? u"callback %1"_q.arg(i)
													: intervals[i].label;
		}
	}
	return result;
}

[[nodiscard]] std::optional<std::size_t> FindCorroboratingHeartbeatGap(
	const Core::UiStallWatchdog::StallEvidence &evidence,
	const std::vector<MainThreadWorkInterval> &heartbeatGaps) {
	if (evidence.durationMilliseconds
			< (kStartupHeartbeatGapThresholdNanoseconds / 1'000'000)
		|| evidence.durationMilliseconds <= 0
		|| evidence.durationMilliseconds
			   > (std::numeric_limits<qint64>::max() / 1'000'000)) {
		return std::nullopt;
	}
	const auto evidenceStart
		= QDateTime::fromString(evidence.startedAt, Qt::ISODateWithMs);
	if (!evidenceStart.isValid()) {
		return std::nullopt;
	}
	const auto evidenceStartMilliseconds = evidenceStart.toMSecsSinceEpoch();
	const auto evidenceDurationMilliseconds = evidence.durationMilliseconds;
	const auto evidenceEndMilliseconds
		= evidenceStartMilliseconds + evidenceDurationMilliseconds;
	auto bestOverlapMilliseconds = qint64(0);
	auto result = std::optional<std::size_t>();
	for (auto i = 0U; i != heartbeatGaps.size(); ++i) {
		const auto &gap = heartbeatGaps[i];
		if (!gap.startedAt.isValid()
			|| (gap.durationNanoseconds
				< kStartupHeartbeatGapThresholdNanoseconds)) {
			continue;
		}
		const auto gapStartMilliseconds = gap.startedAt.toMSecsSinceEpoch();
		const auto gapDurationMilliseconds
			= (gap.durationNanoseconds + 999'999) / 1'000'000;
		const auto gapEndMilliseconds
			= gapStartMilliseconds + gapDurationMilliseconds;
		const auto overlapMilliseconds = std::max(
			qint64(0),
			std::min(gapEndMilliseconds, evidenceEndMilliseconds)
				- std::max(gapStartMilliseconds, evidenceStartMilliseconds));
		const auto requiredOverlapMilliseconds
			= std::max(qint64(1), gapDurationMilliseconds - 50);
		if ((overlapMilliseconds >= requiredOverlapMilliseconds)
			&& (overlapMilliseconds > bestOverlapMilliseconds)) {
			bestOverlapMilliseconds = overlapMilliseconds;
			result = i;
		}
	}
	return result;
}

[[nodiscard]] std::vector<CorroboratedStartupStall>
BuildCorroboratedStartupStalls(
	const std::vector<MainThreadWorkInterval> &heartbeatGaps,
	const std::vector<Core::UiStallWatchdog::StallEvidence> &evidence) {
	auto result = std::vector<CorroboratedStartupStall>();
	auto matchedEvidenceStarts = std::set<QString>();
	for (const auto &candidate : evidence) {
		const auto heartbeatGapIndex
			= FindCorroboratingHeartbeatGap(candidate, heartbeatGaps);
		if (!heartbeatGapIndex
			|| !matchedEvidenceStarts.insert(candidate.startedAt).second) {
			continue;
		}
		const auto &heartbeatGap = heartbeatGaps[*heartbeatGapIndex];
		result.push_back({
        .interval =
            {
                .startedAt = QDateTime::fromString(candidate.startedAt,
                                                   Qt::ISODateWithMs),
                .durationNanoseconds =
                    candidate.durationMilliseconds * 1'000'000,
                .mainThreadWorkNanoseconds =
                    heartbeatGap.mainThreadWorkNanoseconds,
                .processWorkNanoseconds = heartbeatGap.processWorkNanoseconds,
            },
        .heartbeatGapStartedAt = heartbeatGap.startedAt,
        .evidence = candidate,
    });
	}
	return result;
}

[[nodiscard]] bool HeartbeatGapHasSuccessfulWatchdogCoverage(
	const MainThreadWorkInterval &gap,
	const std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>
		&acknowledgements) {
	if (!gap.startedAt.isValid()
		|| (gap.durationNanoseconds
			< kStartupHeartbeatGapThresholdNanoseconds)) {
		return false;
	}
	const auto gapStartMilliseconds = gap.startedAt.toMSecsSinceEpoch();
	const auto gapDurationMilliseconds
		= (gap.durationNanoseconds + 999'999) / 1'000'000;
	const auto gapEndMilliseconds
		= gapStartMilliseconds + gapDurationMilliseconds;
	auto eligible = std::vector<std::pair<qint64, qint64>>();
	for (const auto &acknowledgement : acknowledgements) {
		if ((acknowledgement.responseNanoseconds < 0)
			|| (acknowledgement.responseNanoseconds
				> kMaxStartupWatchdogPingSilenceMilliseconds * 1'000'000)) {
			continue;
		}
		const auto acknowledgedAt = QDateTime::fromString(
			acknowledgement.acknowledgedAt, Qt::ISODateWithMs);
		if (acknowledgedAt.isValid()) {
			eligible.emplace_back(acknowledgedAt.toMSecsSinceEpoch(),
								  acknowledgement.responseNanoseconds);
		}
	}
	std::sort(eligible.begin(), eligible.end());
	auto previous = std::optional<qint64>();
	for (const auto &[acknowledgedAt, responseNanoseconds] : eligible) {
		if (acknowledgedAt < gapStartMilliseconds) {
			previous = acknowledgedAt;
			continue;
		}
		if (!previous
			|| (acknowledgedAt - *previous
				> kMaxStartupWatchdogPingSilenceMilliseconds)) {
			return false;
		}
		previous = acknowledgedAt;
		if (acknowledgedAt >= gapEndMilliseconds) {
			return (acknowledgedAt - gapEndMilliseconds
					<= kMaxStartupWatchdogPingSilenceMilliseconds)
				   && (responseNanoseconds
					   <= kMaxStartupWatchdogPingSilenceMilliseconds
							  * 1'000'000);
		}
	}
	return false;
}

[[nodiscard]] int CountUncoveredStartupHeartbeatGaps(
	const std::vector<MainThreadWorkInterval> &heartbeatGaps,
	const std::vector<CorroboratedStartupStall> &corroboratedStalls,
	const std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>
		&acknowledgements) {
	auto result = 0;
	for (const auto &gap : heartbeatGaps) {
		if (gap.durationNanoseconds
			< kStartupHeartbeatGapThresholdNanoseconds) {
			continue;
		}
		const auto matchedByWatchdog = std::any_of(
			corroboratedStalls.begin(), corroboratedStalls.end(),
			[&](const auto &stall) {
				return stall.heartbeatGapStartedAt == gap.startedAt;
			});
		if (!matchedByWatchdog
			&& !HeartbeatGapHasSuccessfulWatchdogCoverage(gap,
														  acknowledgements)) {
			++result;
		}
	}
	return result;
}

[[nodiscard]] bool AllCorroboratedStartupStallsHaveSchedulerProof(
	const std::vector<CorroboratedStartupStall> &stalls,
	bool processCpuClockAvailable) {
	if (stalls.empty()) {
		return true;
	}
	auto intervals = std::vector<MainThreadWorkInterval>();
	auto evidence
		= std::vector<std::optional<Core::UiStallWatchdog::StallEvidence>>();
	for (const auto &stall : stalls) {
		if (stall.evidence.stack.isEmpty()
			|| (stall.evidence.stack == u"stack unavailable"_q)) {
			return false;
		}
		intervals.push_back(stall.interval);
		evidence.push_back(stall.evidence);
	}
	return AllMainThreadWorkIntervalsHaveSchedulerProof(
		intervals, evidence, processCpuClockAvailable,
		kStartupHeartbeatGapThresholdNanoseconds,
		kMaxStartupHeartbeatThreadWorkNanoseconds,
		kMaxStartupHeartbeatProcessWorkNanoseconds);
}

[[maybe_unused, nodiscard]] bool
StartupWatchdogStallEvidenceRegressionPasses() {
	const auto firstStart = QDateTime::fromString(u"2026-11-09T00:00:00.000Z"_q,
												  Qt::ISODateWithMs);
	const auto secondStart = QDateTime::fromString(
		u"2026-11-09T00:00:01.000Z"_q, Qt::ISODateWithMs);
	const auto gaps = std::vector<MainThreadWorkInterval>{
		{firstStart, 230'000'000, 25'000'000, 50'000'000},
		{secondStart, 150'000'000, 25'000'000, 50'000'000},
	};
	const auto evidence = std::vector<Core::UiStallWatchdog::StallEvidence>{
		{
			.startedAt = firstStart.toString(Qt::ISODateWithMs),
			.durationMilliseconds = 230,
			.schedulerTrace = QString(230, QChar(u'R')),
			.schedulerSampleOffsetsNanoseconds
			= SchedulerSampleOffsetsForDuration(230'000'000),
			.stack = u"scheduler regression"_q,
		},
		{
			.startedAt = secondStart.toString(Qt::ISODateWithMs),
			.durationMilliseconds = 150,
			.schedulerTrace = QString(150, QChar(u'W')),
			.schedulerSampleOffsetsNanoseconds
			= SchedulerSampleOffsetsForDuration(150'000'000),
			.stack = u"app wait regression"_q,
		},
	};
	const auto corroborated = BuildCorroboratedStartupStalls(gaps, evidence);
	if (corroborated.size() != 2) {
		return false;
	}
	const auto runnerScheduledStall
		= std::vector<CorroboratedStartupStall>{corroborated.front()};
	const auto appWaitStall
		= std::vector<CorroboratedStartupStall>{corroborated.back()};
	const auto timerOnlyGap = std::vector<MainThreadWorkInterval>{
		{firstStart.addMSecs(-481), 207'000'000, 30'000'000, 123'315'125},
	};
	const auto unrelatedWatchdogEvidence
		= std::vector<Core::UiStallWatchdog::StallEvidence>{
			{
				.startedAt = u"2026-11-09T00:00:01.676Z"_q,
				.durationMilliseconds = 354,
				.schedulerTrace = QString(30, QChar(u'W')),
				.stack = u"unrelated watchdog stall"_q,
			},
	};
	const auto timerOnlyCorroborated = BuildCorroboratedStartupStalls(
		timerOnlyGap, unrelatedWatchdogEvidence);
	auto timerOnlyAcknowledgements
		= std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>();
	for (auto offset = qint64(-10); offset <= 217; offset += 10) {
		timerOnlyAcknowledgements.push_back({
			.acknowledgedAt
			= timerOnlyGap.front().startedAt.addMSecs(offset).toString(
				Qt::ISODateWithMs),
			.responseNanoseconds = 1'000'000,
		});
	}
	const auto unobservedAppWait = std::vector<MainThreadWorkInterval>{
		{secondStart, 200'000'000, 25'000'000, 50'000'000},
	};
	const auto unobservedAppWaitAcknowledgements
		= std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>{
			{
				.acknowledgedAt
				= secondStart.addMSecs(-10).toString(Qt::ISODateWithMs),
				.responseNanoseconds = 1'000'000,
			},
			{
				.acknowledgedAt
				= secondStart.addMSecs(210).toString(Qt::ISODateWithMs),
				.responseNanoseconds = 210'000'000,
			},
			{
				.acknowledgedAt
				= secondStart.addMSecs(220).toString(Qt::ISODateWithMs),
				.responseNanoseconds = 1'000'000,
			},
	};
	const auto delayedButObservedGap = std::vector<MainThreadWorkInterval>{
		{firstStart, 116'000'000, 25'000'000, 50'000'000},
	};
	const auto delayedButObservedAcknowledgements
		= std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>{
			{
				.acknowledgedAt
				= firstStart.addMSecs(-10).toString(Qt::ISODateWithMs),
				.responseNanoseconds = 1'000'000,
			},
			{
				.acknowledgedAt
				= firstStart.addMSecs(77).toString(Qt::ISODateWithMs),
				.responseNanoseconds = 77'000'000,
			},
			{
				.acknowledgedAt
				= firstStart.addMSecs(136).toString(Qt::ISODateWithMs),
				.responseNanoseconds = 1'000'000,
			},
	};
	const auto highProcessCpuGap = std::vector<MainThreadWorkInterval>{
		{firstStart, 230'000'000, 25'000'000, 120'000'000},
	};
	const auto highProcessCpuStall
		= BuildCorroboratedStartupStalls(highProcessCpuGap, {evidence.front()});
	return AllCorroboratedStartupStallsHaveSchedulerProof(runnerScheduledStall,
														  true)
		   && !AllCorroboratedStartupStallsHaveSchedulerProof(appWaitStall,
															  true)
		   && !AllCorroboratedStartupStallsHaveSchedulerProof(corroborated,
															  true)
		   && timerOnlyCorroborated.empty()
		   && AllCorroboratedStartupStallsHaveSchedulerProof(
			   timerOnlyCorroborated, true)
		   && (CountUncoveredStartupHeartbeatGaps(timerOnlyGap,
												  timerOnlyCorroborated,
												  timerOnlyAcknowledgements)
			   == 0)
		   && (CountUncoveredStartupHeartbeatGaps(
				   unobservedAppWait, {}, unobservedAppWaitAcknowledgements)
			   == 1)
		   && (CountUncoveredStartupHeartbeatGaps(
				   delayedButObservedGap, {},
				   delayedButObservedAcknowledgements)
			   == 0)
		   && (highProcessCpuStall.size() == 1)
		   && !AllCorroboratedStartupStallsHaveSchedulerProof(
			   highProcessCpuStall, true);
}

[[nodiscard]] bool MainThreadCpuWorkWithinBudget(qint64 workNanoseconds,
												 qint64 budgetNanoseconds);

struct MainThreadWorkEstimate final {
	qint64 blockedNanoseconds = -1;
	qint64 estimatedWorkNanoseconds = -1;
	bool wallFallbackRequired = false;
};

struct MainThreadWorkBudgetAssessment final {
	bool schedulerEvidenceAvailable = false;
	qint64 workNanoseconds = -1;
	bool withinBudget = false;
};

[[nodiscard]] MainThreadWorkEstimate EstimateMainThreadWork(
	qint64 mainThreadCpuNanoseconds, qint64 wallNanoseconds,
	const QString &schedulerTrace,
	const std::vector<qint64> &sampleOffsetsNanoseconds,
	const std::optional<SchedulerBoundarySample> &before = std::nullopt,
	const std::optional<SchedulerBoundarySample> &after = std::nullopt,
	const std::vector<qint64> *sampleMainThreadCpuNanoseconds = nullptr,
	qint64 mainThreadCpuEndNanoseconds = -1) {
	if (wallNanoseconds < 0) {
		return {};
	}
	const auto fallbackWorkNanoseconds
		= std::max(wallNanoseconds, mainThreadCpuNanoseconds);
	if (schedulerTrace.isEmpty() || (schedulerTrace == u"none"_q)) {
		return {-1, fallbackWorkNanoseconds, false};
	}
	const auto pairedSamples
		= std::min(static_cast<std::size_t>(schedulerTrace.size()),
				   sampleOffsetsNanoseconds.size());
	const auto wallFallbackRequired = [&] {
		for (auto i = std::size_t(0); i != pairedSamples; ++i) {
			const auto offset = sampleOffsetsNanoseconds[i];
			if ((offset >= 0) && (offset <= wallNanoseconds)
				&& (schedulerTrace[qsizetype(i)] != u'R')) {
				return true;
			}
		}
		for (auto i = pairedSamples; i != sampleOffsetsNanoseconds.size();
			 ++i) {
			const auto offset = sampleOffsetsNanoseconds[i];
			if ((offset >= 0) && (offset <= wallNanoseconds)) {
				return true;
			}
		}
		for (auto i = pairedSamples;
			 i != static_cast<std::size_t>(schedulerTrace.size()); ++i) {
			if (schedulerTrace[qsizetype(i)] != u'R') {
				return true;
			}
		}
		return false;
	}();
	const auto incompleteEstimate = MainThreadWorkEstimate{
		.blockedNanoseconds = -1,
		.estimatedWorkNanoseconds = fallbackWorkNanoseconds,
		.wallFallbackRequired = wallFallbackRequired,
	};
	if (schedulerTrace.size() != qsizetype(sampleOffsetsNanoseconds.size())) {
		return incompleteEstimate;
	} else if (mainThreadCpuNanoseconds < 0) {
		return {};
	}
	constexpr auto kMaximumSampleGapNanoseconds = qint64(25'000'000);
	auto blockedNanoseconds = qint64(0);
	auto previousOffset = qint64(0);
	auto hasPreviousOffset = false;
	auto lastInWindowOffset = qint64(0);
	auto previousState = QChar();
	auto previousCpuNanoseconds = qint64(-1);
	auto hasInWindowSample = false;
	const auto cpuDelta = [](qint64 start, qint64 end, qint64 gap) {
		return (start >= 0 && end >= start) ? std::min(gap, end - start)
											: qint64(0);
	};
	// A running sample can omit its current run interval until the next
	// non-running sample, so that later CPU delta may predate this gap.
	const auto cpuDeltaKnownInsideGap
		= [&](qint64 start, qint64 end, qint64 gap,
			  bool previousSampleWasNotRunning) {
			  return previousSampleWasNotRunning ? cpuDelta(start, end, gap)
												 : qint64(0);
		  };
	const auto addBlockedGap
		= [&](qint64 gap, bool blocked, qint64 cpuNanoseconds) {
			  if (blocked) {
				  blockedNanoseconds += gap - std::min(gap, cpuNanoseconds);
			  }
		  };
	for (auto i = std::size_t(0); i != sampleOffsetsNanoseconds.size(); ++i) {
		const auto offset = sampleOffsetsNanoseconds[i];
		if ((offset < 0) || (hasPreviousOffset && (offset < previousOffset))) {
			return incompleteEstimate;
		}
		previousOffset = offset;
		hasPreviousOffset = true;
		if (offset > wallNanoseconds) {
			continue;
		}
		const auto state = schedulerTrace[qsizetype(i)];
		if ((state != u'R') && (state != u'W') && (state != u'U')) {
			return incompleteEstimate;
		}
		const auto hasSampleCpu = sampleMainThreadCpuNanoseconds
								  && (sampleMainThreadCpuNanoseconds->size()
									  == sampleOffsetsNanoseconds.size());
		const auto sampleCpuNanoseconds
			= hasSampleCpu ? (*sampleMainThreadCpuNanoseconds)[i] : qint64(-1);
		const auto gap = offset - lastInWindowOffset;
		if (gap > kMaximumSampleGapNanoseconds) {
			return incompleteEstimate;
		}
		if (!hasInWindowSample && gap && before) {
			if ((before->distanceNanoseconds < 0)
				|| (before->distanceNanoseconds
					> kMaximumSampleGapNanoseconds - gap)
				|| ((before->state != 'R') && (before->state != 'W')
					&& (before->state != 'U'))) {
				return incompleteEstimate;
			}
			addBlockedGap(gap, (before->state != 'R') || (state != u'R'), 0);
		} else if (!hasInWindowSample) {
			addBlockedGap(gap, true, 0);
		} else {
			addBlockedGap(gap, (previousState != u'R') || (state != u'R'),
						  cpuDeltaKnownInsideGap(previousCpuNanoseconds,
												 sampleCpuNanoseconds, gap,
												 previousState != u'R'));
		}
		lastInWindowOffset = offset;
		previousState = state;
		previousCpuNanoseconds = sampleCpuNanoseconds;
		hasInWindowSample = true;
	}
	if (!hasInWindowSample
		|| (wallNanoseconds - lastInWindowOffset
			> kMaximumSampleGapNanoseconds)) {
		return incompleteEstimate;
	}
	const auto tail = wallNanoseconds - lastInWindowOffset;
	if (tail && after) {
		if ((after->distanceNanoseconds < 0)
			|| (after->distanceNanoseconds
				> kMaximumSampleGapNanoseconds - tail)
			|| ((after->state != 'R') && (after->state != 'W')
				&& (after->state != 'U'))) {
			return incompleteEstimate;
		}
		addBlockedGap(tail, (previousState != u'R') || (after->state != 'R'),
					  cpuDeltaKnownInsideGap(previousCpuNanoseconds,
											 mainThreadCpuEndNanoseconds, tail,
											 previousState != u'R'));
	} else {
		addBlockedGap(tail, true,
					  cpuDeltaKnownInsideGap(previousCpuNanoseconds,
											 mainThreadCpuEndNanoseconds, tail,
											 previousState != u'R'));
	}
	if (mainThreadCpuNanoseconds
		> std::numeric_limits<qint64>::max() - blockedNanoseconds) {
		return {};
	}
	return {
		blockedNanoseconds,
		std::max(mainThreadCpuNanoseconds,
				 std::min(wallNanoseconds,
						  mainThreadCpuNanoseconds + blockedNanoseconds)),
		false,
	};
}

[[nodiscard]] MainThreadWorkEstimate
EstimateMainThreadWork(qint64 mainThreadCpuNanoseconds, qint64 wallNanoseconds,
					   const SchedulerTraceWindow &schedulerSamples) {
	return EstimateMainThreadWork(
		mainThreadCpuNanoseconds, wallNanoseconds, schedulerSamples.trace,
		schedulerSamples.sampleOffsetsNanoseconds, schedulerSamples.before,
		schedulerSamples.after,
		&schedulerSamples.sampleMainThreadCpuNanoseconds,
		schedulerSamples.mainThreadCpuEndNanoseconds);
}

[[nodiscard]] MainThreadWorkBudgetAssessment
AssessMainThreadWorkBudget(const MainThreadWorkEstimate &estimate,
						   qint64 mainThreadCpuNanoseconds,
						   qint64 budgetNanoseconds) {
	const auto schedulerEvidenceAvailable = estimate.blockedNanoseconds >= 0;
	const auto workNanoseconds = schedulerEvidenceAvailable
									 ? estimate.estimatedWorkNanoseconds
									 : (estimate.wallFallbackRequired
											? estimate.estimatedWorkNanoseconds
											: mainThreadCpuNanoseconds);
	return {
		schedulerEvidenceAvailable,
		workNanoseconds,
		(budgetNanoseconds > 0) && (workNanoseconds >= 0)
			&& (workNanoseconds < budgetNanoseconds),
	};
}

[[nodiscard]] bool MainThreadWorkBudgetEvidenceWithinBudget(
	const MainThreadWorkBudgetAssessment &assessment, qint64 wallNanoseconds,
	qint64 budgetNanoseconds) {
	return assessment.withinBudget
		   && ((wallNanoseconds < budgetNanoseconds)
			   || assessment.schedulerEvidenceAvailable);
}

constexpr auto kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds = 5'000'000;

[[nodiscard]] bool MainThreadWorkBudgetIsUntracedWallOverrun(
	const MainThreadWorkBudgetAssessment &assessment, qint64 wallNanoseconds,
	qint64 budgetNanoseconds) {
	return !assessment.schedulerEvidenceAvailable && assessment.withinBudget
		   && (assessment.workNanoseconds
			   <= kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds)
		   && (budgetNanoseconds > 0) && (wallNanoseconds >= budgetNanoseconds);
}

struct MainThreadWorkBudgetRun final {
	bool Observe(const MainThreadWorkBudgetAssessment &assessment,
				 qint64 wallNanoseconds, qint64 budgetNanoseconds,
				 qint64 windowStartedAtSteadyNanoseconds = -1) {
		const auto withinBudget = MainThreadWorkBudgetEvidenceWithinBudget(
			assessment, wallNanoseconds, budgetNanoseconds);
		if (withinBudget) {
			return true;
		}
		if (MainThreadWorkBudgetIsUntracedWallOverrun(
				assessment, wallNanoseconds, budgetNanoseconds)) {
			if ((windowStartedAtSteadyNanoseconds >= 0) && (wallNanoseconds > 0)
				&& (windowStartedAtSteadyNanoseconds
					<= std::numeric_limits<qint64>::max() - wallNanoseconds)) {
				untracedWallOverrunWindows.push_back({
					windowStartedAtSteadyNanoseconds,
					windowStartedAtSteadyNanoseconds + wallNanoseconds,
				});
			} else {
				++unanchoredUntracedWallOverruns;
			}
		} else {
			hasHardFailure = true;
		}
		return false;
	}

	[[nodiscard]] int UntracedWallOverrunCount() const {
		auto windows = untracedWallOverrunWindows;
		std::sort(begin(windows), end(windows));
		auto result = unanchoredUntracedWallOverruns;
		auto currentEnd = qint64(-1);
		for (const auto &[start, end] : windows) {
			if (start < currentEnd) {
				currentEnd = std::max(currentEnd, end);
			} else {
				++result;
				currentEnd = end;
			}
		}
		return result;
	}

	[[nodiscard]] bool WithinBudget() const {
		return !hasHardFailure && (UntracedWallOverrunCount() <= 1);
	}

	std::vector<std::pair<qint64, qint64>> untracedWallOverrunWindows;
	int unanchoredUntracedWallOverruns = 0;
	bool hasHardFailure = false;
};

struct StartupWorkEstimate final {
	SchedulerTraceWindow schedulerSamples;
	MainThreadWorkEstimate estimate;
};

[[nodiscard]] StartupWorkEstimate EstimateStartupWork(
	const MainThreadWorkInterval &interval,
	const std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>
		&acknowledgements,
	const std::vector<Core::UiStallWatchdog::StallEvidence> &stallEvidence,
	const std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>
		&continuousSchedulerSamples) {
	const auto estimateFor = [&](const SchedulerTraceWindow &samples) {
		return EstimateMainThreadWork(interval.mainThreadWorkNanoseconds,
									  interval.durationNanoseconds, samples);
	};
	auto schedulerSamples
		= SchedulerTraceForInterval(interval, continuousSchedulerSamples);
	auto estimate = estimateFor(schedulerSamples);
	if (schedulerSamples.capturePending || (estimate.blockedNanoseconds < 0)) {
		auto acknowledgementSamples
			= SchedulerTraceForInterval(interval, acknowledgements);
		const auto acknowledgementEstimate
			= estimateFor(acknowledgementSamples);
		const auto acknowledgementNeedsStallFallback
			= acknowledgementSamples.capturePending
			  || (acknowledgementEstimate.blockedNanoseconds < 0);
		if (!acknowledgementSamples.capturePending
			&& (acknowledgementEstimate.blockedNanoseconds >= 0)) {
			schedulerSamples = std::move(acknowledgementSamples);
			estimate = acknowledgementEstimate;
		} else if ((acknowledgementEstimate.blockedNanoseconds > 0)
				   || acknowledgementEstimate.wallFallbackRequired) {
			schedulerSamples = std::move(acknowledgementSamples);
			estimate = acknowledgementEstimate;
		}
		if (acknowledgementNeedsStallFallback) {
			const auto matchingStall = FindMatchingMainThreadWorkEvidence(
				interval, stallEvidence,
				kStartupHeartbeatGapThresholdNanoseconds);
			if (matchingStall) {
				auto stallSamples
					= SchedulerTraceForInterval(interval, *matchingStall);
				const auto stallEstimate = estimateFor(stallSamples);
				if (!stallSamples.capturePending
					&& (stallEstimate.blockedNanoseconds >= 0)) {
					schedulerSamples = std::move(stallSamples);
					estimate = stallEstimate;
				}
			}
		}
	}
	return {std::move(schedulerSamples), estimate};
}

[[nodiscard]] bool MainThreadWorkEstimateWithinBudget(
	qint64 mainThreadCpuNanoseconds, qint64 wallNanoseconds,
	const QString &schedulerTrace,
	const std::vector<qint64> &sampleOffsetsNanoseconds,
	qint64 budgetNanoseconds) {
	const auto estimate
		= EstimateMainThreadWork(mainThreadCpuNanoseconds, wallNanoseconds,
								 schedulerTrace, sampleOffsetsNanoseconds);
	return AssessMainThreadWorkBudget(estimate, mainThreadCpuNanoseconds,
									  budgetNanoseconds)
		.withinBudget;
}

[[nodiscard]] bool
MainThreadEstimatedWorkWithinBudget(qint64 workNanoseconds,
									qint64 budgetNanoseconds) {
	return (workNanoseconds >= 0) && (workNanoseconds < budgetNanoseconds);
}

void AccumulateMainThreadWorkEstimate(qint64 &aggregateNanoseconds,
									  qint64 estimateNanoseconds) {
	if ((aggregateNanoseconds < 0) || (estimateNanoseconds < 0)) {
		aggregateNanoseconds = -1;
	} else {
		aggregateNanoseconds
			= std::max(aggregateNanoseconds, estimateNanoseconds);
	}
}

[[nodiscard]] bool MainThreadBlockedWorkBudgetRegressionPasses() {
	const auto coveredOffsets = [](qint64 duration) {
		auto result = SchedulerSampleOffsetsForDuration(duration);
		while (!result.empty() && (result.back() > duration)) {
			result.pop_back();
		}
		if (result.empty() || (result.back() < duration)) {
			result.push_back(duration);
		}
		return result;
	};
	const auto startupOffsets = coveredOffsets(101'000'000);
	const auto switchOffsets = coveredOffsets(225'000'000);
	const auto slowSwitchOffsets = coveredOffsets(227'000'000);
	const auto selectionOffsets = coveredOffsets(60'000'000);
	const auto gap25 = EstimateMainThreadWork(
		0, 100'000'000, u"RRRRR"_q,
		{0, 25'000'000, 50'000'000, 75'000'000, 100'000'000});
	const auto gap26 = EstimateMainThreadWork(
		0, 104'000'000, u"RRRRR"_q,
		{0, 26'000'000, 52'000'000, 78'000'000, 104'000'000});
	const auto waitingEnd = EstimateMainThreadWork(
		0, 100'000'000, u"RRRRW"_q,
		{0, 25'000'000, 50'000'000, 75'000'000, 100'000'000});
	const auto uninterruptibleMiddle = EstimateMainThreadWork(
		0, 100'000'000, u"RRURR"_q,
		{0, 25'000'000, 50'000'000, 75'000'000, 100'000'000});
	const auto uncoveredEdges = EstimateMainThreadWork(
		0, 100'000'000, u"RRRR"_q,
		{10'000'000, 35'000'000, 60'000'000, 85'000'000});
	const auto uncoveredEdge26 = EstimateMainThreadWork(
		0, 100'000'000, u"RRRR"_q,
		{26'000'000, 50'000'000, 75'000'000, 100'000'000});
	const auto blocked = EstimateMainThreadWork(
		0, 101'000'000, QString(int(startupOffsets.size()), QChar(u'W')),
		startupOffsets);
	const auto runnable = EstimateMainThreadWork(
		18'000'000, 225'000'000,
		QString(int(switchOffsets.size()), QChar(u'R')), switchOffsets);
	const auto unknownState = EstimateMainThreadWork(
		18'000'000, 225'000'000,
		QString(int(switchOffsets.size()), QChar(u'?')), switchOffsets);
	auto partiallyUnknownTrace
		= QString(int(switchOffsets.size()), QChar(u'R'));
	partiallyUnknownTrace[partiallyUnknownTrace.size() / 2] = QChar(u'?');
	const auto partiallyUnknownState = EstimateMainThreadWork(
		18'000'000, 225'000'000, partiallyUnknownTrace, switchOffsets);
	auto negativeOffsetSamples = switchOffsets;
	negativeOffsetSamples.front() = -1;
	const auto negativeOffset = EstimateMainThreadWork(
		18'000'000, 225'000'000,
		QString(int(switchOffsets.size()), QChar(u'R')), negativeOffsetSamples);
	const auto initialSelectionOverBudget = EstimateMainThreadWork(
		52'107'000, 227'000'000,
		QString(int(slowSwitchOffsets.size()), QChar(u'R')), slowSwitchOffsets);
	const auto boundedSwitch = EstimateMainThreadWork(
		45'500'000, 227'000'000,
		QString(int(slowSwitchOffsets.size()), QChar(u'R')), slowSwitchOffsets);
	const auto blockedTailTrace
		= QString(int(switchOffsets.size() - 100), QChar(u'R'))
		  + QString(100, QChar(u'W'));
	const auto blockedTail = EstimateMainThreadWork(
		18'000'000, 225'000'000, blockedTailTrace, switchOffsets);
	const auto blockedTailNanoseconds
		= 225'000'000 - switchOffsets[switchOffsets.size() - 101];
	const auto clustered = EstimateMainThreadWork(0, 200'000'000, u"RRR"_q,
												  {0, 1'000'000, 2'000'000});
	const auto uncoveredMiddle = EstimateMainThreadWork(
		0, 200'000'000, QString(5, QChar(u'R')),
		{0, 5'000'000, 10'000'000, 190'000'000, 200'000'000});
	const auto uncoveredWaitingGap = EstimateMainThreadWork(
		1'000'000, 200'000'000, u"RW"_q, {0, 30'000'000});
	const auto uncoveredUninterruptibleGap = EstimateMainThreadWork(
		1'000'000, 200'000'000, u"RU"_q, {0, 30'000'000});
	const auto uncoveredUnknownGap = EstimateMainThreadWork(
		1'000'000, 200'000'000, u"R?"_q, {0, 30'000'000});
	const auto uncoveredRunnableGap = EstimateMainThreadWork(
		1'000'000, 200'000'000, u"RR"_q, {0, 30'000'000});
	const auto sparseStartupOffsets = std::vector<qint64>{
		0,			 12'500'000,  25'000'000,  37'500'000,	50'000'000,
		62'500'000,	 75'000'000,  87'500'000,  100'000'000, 112'500'000,
		125'000'000, 137'500'000, 150'000'000, 162'500'000, 175'000'000,
		187'500'000, 200'000'000, 212'500'000, 225'000'000,
	};
	const auto sparseStartupTrace
		= QString(15, QChar(u'R')) + QString(4, QChar(u'W'));
	const auto sparseStartup = EstimateMainThreadWork(
		18'000'000, 225'000'000, sparseStartupTrace, sparseStartupOffsets);
	auto sixMillisecondGapOffsets = std::vector<qint64>();
	for (auto offset = qint64(0); offset <= 222'000'000; offset += 6'000'000) {
		sixMillisecondGapOffsets.push_back(offset);
	}
	const auto sixMillisecondGap = EstimateMainThreadWork(
		18'000'000, 225'000'000,
		QString(int(sixMillisecondGapOffsets.size()), QChar(u'R')),
		sixMillisecondGapOffsets);
	const auto sparseBlockedTailOffsets = std::vector<qint64>{
		0,
		75'000'000,
		150'000'000,
		225'000'000,
	};
	const auto sparseBlockedTail = EstimateMainThreadWork(
		18'000'000, 225'000'000, u"RRRW"_q, sparseBlockedTailOffsets);
	const auto uncoveredWaitingGapAssessment = AssessMainThreadWorkBudget(
		uncoveredWaitingGap, 1'000'000, 100'000'000);
	const auto unknownStateAssessment
		= AssessMainThreadWorkBudget(unknownState, 18'000'000, 100'000'000);
	const auto uncoveredUninterruptibleGapAssessment
		= AssessMainThreadWorkBudget(uncoveredUninterruptibleGap, 1'000'000,
									 100'000'000);
	const auto uncoveredUnknownGapAssessment = AssessMainThreadWorkBudget(
		uncoveredUnknownGap, 1'000'000, 100'000'000);
	const auto uncoveredRunnableGapAssessment = AssessMainThreadWorkBudget(
		uncoveredRunnableGap, 1'000'000, 100'000'000);
	auto uncoveredWaitingGapRun = MainThreadWorkBudgetRun();
	const auto uncoveredWaitingGapWithinBudget = uncoveredWaitingGapRun.Observe(
		uncoveredWaitingGapAssessment, 200'000'000, 100'000'000);
	auto uncoveredUninterruptibleGapRun = MainThreadWorkBudgetRun();
	const auto uncoveredUninterruptibleGapWithinBudget
		= uncoveredUninterruptibleGapRun.Observe(
			uncoveredUninterruptibleGapAssessment, 200'000'000, 100'000'000);
	auto uncoveredUnknownGapRun = MainThreadWorkBudgetRun();
	const auto uncoveredUnknownGapWithinBudget = uncoveredUnknownGapRun.Observe(
		uncoveredUnknownGapAssessment, 200'000'000, 100'000'000);
	auto uncoveredRunnableGapRun = MainThreadWorkBudgetRun();
	const auto uncoveredRunnableGapWithinBudget
		= uncoveredRunnableGapRun.Observe(uncoveredRunnableGapAssessment,
										  200'000'000, 100'000'000);
	const auto sparseBlockedTailAssessment = AssessMainThreadWorkBudget(
		sparseBlockedTail, 18'000'000, 100'000'000);
	auto sparseBlockedTailRun = MainThreadWorkBudgetRun();
	const auto sparseBlockedTailWithinBudget = sparseBlockedTailRun.Observe(
		sparseBlockedTailAssessment, 225'000'000, 100'000'000);
	const auto noSamples
		= EstimateMainThreadWork(0, 101'000'000, u"none"_q, {});
	const auto runnerSchedulingNoise
		= EstimateMainThreadWork(1'138'000, 105'113'167, u"none"_q, {});
	const auto runnerSchedulingNoiseAssessment = AssessMainThreadWorkBudget(
		runnerSchedulingNoise, 1'138'000, 100'000'000);
	const auto missingTraceLongWall
		= EstimateMainThreadWork(1'138'000, 200'000'000, u"none"_q, {});
	const auto missingTraceLongWallAssessment = AssessMainThreadWorkBudget(
		missingTraceLongWall, 1'138'000, 100'000'000);
	const auto missingTraceCpuStall
		= EstimateMainThreadWork(101'000'000, 105'113'167, u"none"_q, {});
	const auto missingTraceCpuStallAssessment = AssessMainThreadWorkBudget(
		missingTraceCpuStall, 101'000'000, 100'000'000);
	const auto blockedStartupAssessment
		= AssessMainThreadWorkBudget(blocked, 0, 100'000'000);
	const auto blockedHistorySelection = EstimateMainThreadWork(
		0, 60'000'000, QString(int(selectionOffsets.size()), QChar(u'W')),
		selectionOffsets);
	const auto blockedSelectionAssessment = AssessMainThreadWorkBudget(
		blockedHistorySelection, 0, kMaxChatSwitchNanoseconds);
	const auto missingTraceInitialSelection
		= EstimateMainThreadWork(40'000'000, 135'000'000, u"none"_q, {});
	const auto missingTraceInitialSelectionAssessment
		= AssessMainThreadWorkBudget(missingTraceInitialSelection, 40'000'000,
									 kMaxChatSwitchNanoseconds);
	const auto missingTraceLowCpuInitialSelection
		= EstimateMainThreadWork(1'138'000, 135'000'000, u"none"_q, {});
	const auto missingTraceLowCpuInitialSelectionAssessment
		= AssessMainThreadWorkBudget(missingTraceLowCpuInitialSelection,
									 1'138'000, kMaxChatSwitchNanoseconds);
	auto untracedInitialSelectionWithHighCpu = MainThreadWorkBudgetRun();
	const auto missingTraceHighCpuInitialSelectionGateWithinBudget
		= untracedInitialSelectionWithHighCpu.Observe(
			missingTraceInitialSelectionAssessment, 135'000'000,
			kMaxChatSwitchNanoseconds);
	auto oneUntracedWallOverrun = MainThreadWorkBudgetRun();
	const auto missingTraceLowCpuInitialSelectionGateWithinBudget
		= oneUntracedWallOverrun.Observe(
			missingTraceLowCpuInitialSelectionAssessment, 135'000'000,
			kMaxChatSwitchNanoseconds, 100'000'000);
	auto overlappingUntracedWallOverruns = MainThreadWorkBudgetRun();
	overlappingUntracedWallOverruns.Observe(
		missingTraceLowCpuInitialSelectionAssessment, 135'000'000,
		kMaxChatSwitchNanoseconds, 100'000'000);
	overlappingUntracedWallOverruns.Observe(
		missingTraceLowCpuInitialSelectionAssessment, 135'000'000,
		kMaxChatSwitchNanoseconds, 150'000'000);
	auto firstDialogsRunnerPause = MainThreadWorkBudgetRun();
	const auto missingTraceFirstDialogsEstimate
		= EstimateMainThreadWork(1'000'000, 60'000'000, u"none"_q, {});
	const auto missingTraceFirstDialogsAssessment = AssessMainThreadWorkBudget(
		missingTraceFirstDialogsEstimate, 1'000'000, kMaxChatSwitchNanoseconds);
	const auto missingTraceFirstDialogsGateWithinBudget
		= firstDialogsRunnerPause.Observe(missingTraceFirstDialogsAssessment,
										  60'000'000, kMaxChatSwitchNanoseconds,
										  1'000'000'000);
	auto twoUntracedWallOverruns = MainThreadWorkBudgetRun();
	twoUntracedWallOverruns.Observe(
		missingTraceLowCpuInitialSelectionAssessment, 135'000'000,
		kMaxChatSwitchNanoseconds, 100'000'000);
	twoUntracedWallOverruns.Observe(
		missingTraceLowCpuInitialSelectionAssessment, 135'000'000,
		kMaxChatSwitchNanoseconds, 300'000'000);
	auto tracedBlockedRun = MainThreadWorkBudgetRun();
	tracedBlockedRun.Observe(blockedSelectionAssessment, 60'000'000,
							 kMaxChatSwitchNanoseconds);
	auto untracedCpuStallRun = MainThreadWorkBudgetRun();
	untracedCpuStallRun.Observe(missingTraceCpuStallAssessment, 105'113'167,
								100'000'000);
	const auto noInWindowSamples
		= EstimateMainThreadWork(18'000'000, 225'000'000, u"RRR"_q,
								 {226'000'000, 227'000'000, 228'000'000});
	const auto bracketedWindow = MainThreadWorkInterval{
		.durationNanoseconds = 60'000'000,
		.startedAtSteadyNanoseconds = 100'000'000,
	};
	const auto bracketedSamples
		= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>{
			{.sampledAtSteadyNanoseconds = 95'000'000, .state = 'R'},
			{.sampledAtSteadyNanoseconds = 105'000'000, .state = 'R'},
			{.sampledAtSteadyNanoseconds = 125'000'000, .state = 'R'},
			{.sampledAtSteadyNanoseconds = 145'000'000, .state = 'R'},
			{.sampledAtSteadyNanoseconds = 155'000'000, .state = 'R'},
			{.sampledAtSteadyNanoseconds = 165'000'000, .state = 'R'},
	};
	const auto bracketed
		= SchedulerTraceForInterval(bracketedWindow, bracketedSamples);
	const auto bracketedEstimate = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, bracketed.trace,
		bracketed.sampleOffsetsNanoseconds, bracketed.before, bracketed.after);
	auto waitingBeforeSamples = bracketedSamples;
	waitingBeforeSamples.front().state = 'W';
	const auto waitingBefore
		= SchedulerTraceForInterval(bracketedWindow, waitingBeforeSamples);
	const auto waitingBeforeEstimate = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, waitingBefore.trace,
		waitingBefore.sampleOffsetsNanoseconds, waitingBefore.before,
		waitingBefore.after);
	auto waitingAfterSamples = bracketedSamples;
	waitingAfterSamples.back().state = 'U';
	const auto waitingAfter
		= SchedulerTraceForInterval(bracketedWindow, waitingAfterSamples);
	const auto waitingAfterEstimate = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, waitingAfter.trace,
		waitingAfter.sampleOffsetsNanoseconds, waitingAfter.before,
		waitingAfter.after);
	auto edge25Samples = bracketedSamples;
	edge25Samples.front().sampledAtSteadyNanoseconds = 80'000'000;
	const auto edge25
		= SchedulerTraceForInterval(bracketedWindow, edge25Samples);
	const auto edge25Estimate = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, edge25.trace,
		edge25.sampleOffsetsNanoseconds, edge25.before, edge25.after);
	auto edge26Samples = bracketedSamples;
	edge26Samples.front().sampledAtSteadyNanoseconds = 79'000'000;
	const auto edge26
		= SchedulerTraceForInterval(bracketedWindow, edge26Samples);
	const auto edge26Estimate = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, edge26.trace,
		edge26.sampleOffsetsNanoseconds, edge26.before, edge26.after);
	auto unknownBeforeSamples = bracketedSamples;
	unknownBeforeSamples.front().state = '?';
	const auto unknownBefore
		= SchedulerTraceForInterval(bracketedWindow, unknownBeforeSamples);
	const auto unknownBeforeEstimate = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, unknownBefore.trace,
		unknownBefore.sampleOffsetsNanoseconds, unknownBefore.before,
		unknownBefore.after);
	const auto withoutBoundaries = EstimateMainThreadWork(
		45'000'000, bracketedWindow.durationNanoseconds, bracketed.trace,
		bracketed.sampleOffsetsNanoseconds);
	const auto overCpuBudget = EstimateMainThreadWork(
		52'000'000, bracketedWindow.durationNanoseconds, bracketed.trace,
		bracketed.sampleOffsetsNanoseconds, bracketed.before, bracketed.after);
	const auto overlappingSampleIntervals
		= EstimateMainThreadWork(9'463'000, 43'293'250, u"RWWWWWW"_q,
								 {1'150'125, 11'912'542, 15'821'250, 24'153'917,
								  33'195'292, 34'667'417, 40'819'542},
								 SchedulerBoundarySample{'R', 9'084'042},
								 SchedulerBoundarySample{'U', 5'872'708});
	const auto cpuOverlapWindow = SchedulerTraceForInterval(
		MainThreadWorkInterval{
			.durationNanoseconds = 100'000'000,
			.startedAtSteadyNanoseconds = 100'000'000,
			.mainThreadCpuEndNanoseconds = 40'000'000,
		},
		std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>{
			{.sampledAtSteadyNanoseconds = 100'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 0},
			{.sampledAtSteadyNanoseconds = 110'000'000,
			 .state = 'W',
			 .mainThreadCpuNanoseconds = 5'000'000},
			{.sampledAtSteadyNanoseconds = 120'000'000,
			 .state = 'W',
			 .mainThreadCpuNanoseconds = 5'000'000},
			{.sampledAtSteadyNanoseconds = 130'000'000,
			 .state = 'W',
			 .mainThreadCpuNanoseconds = 5'000'000},
			{.sampledAtSteadyNanoseconds = 140'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 10'000'000},
			{.sampledAtSteadyNanoseconds = 150'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 15'000'000},
			{.sampledAtSteadyNanoseconds = 160'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 20'000'000},
			{.sampledAtSteadyNanoseconds = 170'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 25'000'000},
			{.sampledAtSteadyNanoseconds = 180'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 30'000'000},
			{.sampledAtSteadyNanoseconds = 190'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 35'000'000},
			{.sampledAtSteadyNanoseconds = 200'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 40'000'000},
		});
	const auto cpuOverlapEstimate
		= EstimateMainThreadWork(40'000'000, 100'000'000, cpuOverlapWindow);
	// The R sample is stale; the following W sample charges CPU accumulated
	// before its gap. That delta must not erase the near-budget wait.
	const auto delayedCpuAccountingWindow = SchedulerTraceForInterval(
		MainThreadWorkInterval{
			.durationNanoseconds = 55'000'000,
			.startedAtSteadyNanoseconds = 400'000'000,
			.mainThreadCpuEndNanoseconds = 148'000'000,
		},
		std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>{
			{.sampledAtSteadyNanoseconds = 400'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 100'000'000},
			{.sampledAtSteadyNanoseconds = 410'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 100'000'000},
			{.sampledAtSteadyNanoseconds = 414'000'000,
			 .state = 'W',
			 .mainThreadCpuNanoseconds = 104'000'000},
			{.sampledAtSteadyNanoseconds = 415'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 104'000'000},
			{.sampledAtSteadyNanoseconds = 435'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 124'000'000},
			{.sampledAtSteadyNanoseconds = 455'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 148'000'000},
		});
	const auto delayedCpuAccountingEstimate = EstimateMainThreadWork(
		48'000'000, 55'000'000, delayedCpuAccountingWindow);
	const auto sparseCpuWindow = SchedulerTraceForInterval(
		MainThreadWorkInterval{
			.durationNanoseconds = 65'000'000,
			.startedAtSteadyNanoseconds = 300'000'000,
			.mainThreadCpuEndNanoseconds = 12'000'000,
		},
		std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>{
			{.sampledAtSteadyNanoseconds = 300'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 0},
			{.sampledAtSteadyNanoseconds = 310'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 2'000'000},
			{.sampledAtSteadyNanoseconds = 340'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 8'000'000},
			{.sampledAtSteadyNanoseconds = 365'000'000,
			 .state = 'R',
			 .mainThreadCpuNanoseconds = 12'000'000},
		});
	const auto sparseCpuEstimate
		= EstimateMainThreadWork(12'000'000, 65'000'000, sparseCpuWindow);
	const auto cpuOverWall = EstimateMainThreadWork(
		52'000'000, 49'000'000, u"WWW"_q, {0, 24'500'000, 49'000'000});
	const auto nearBudgetMissingScheduler
		= EstimateMainThreadWork(50'010'000, 49'980'000, u"none"_q, {});
	const auto nearBudgetIncompleteScheduler
		= EstimateMainThreadWork(50'010'000, 49'980'000, u"R"_q, {0});
	const auto callbackOffsets = coveredOffsets(200'000'000);
	const auto blockedAttachMenuCallback = EstimateMainThreadWork(
		12'000'000, 200'000'000,
		QString(int(callbackOffsets.size()), QChar(u'W')), callbackOffsets);
	const auto unmeasuredAttachMenuCallback
		= EstimateMainThreadWork(12'000'000, 200'000'000, u"none"_q, {});
	const auto acknowledgementSamples = std::vector<qint64>{
		0, 1'000'000, 2'000'000, 3'000'000, 4'000'000, 5'000'000, 6'000'000,
	};
	const auto acknowledgementWindow = MainThreadWorkInterval{
		.durationNanoseconds = 10'000'000,
		.startedAtSteadyNanoseconds = 10'000'000,
	};
	const auto capturedWindow = SchedulerTraceForInterval(
		acknowledgementWindow,
		{
			{
				.acknowledgedAtNanoseconds = 14'000'000,
				.sequence = 1,
				.postedAtSteadyNanoseconds = 8'000'000,
				.schedulerTrace = QString(7, QChar(u'R')),
				.schedulerSampleOffsetsNanoseconds = acknowledgementSamples,
				.schedulerTraceComplete = true,
			},
			{
				.acknowledgedAtNanoseconds = 22'000'000,
				.sequence = 2,
				.postedAtSteadyNanoseconds = 16'000'000,
				.schedulerTrace = QString(7, QChar(u'R')),
				.schedulerSampleOffsetsNanoseconds = acknowledgementSamples,
				.schedulerTraceComplete = true,
			},
		});
	const auto capturedWindowEstimate = EstimateMainThreadWork(
		18'000'000, acknowledgementWindow.durationNanoseconds,
		capturedWindow.trace, capturedWindow.sampleOffsetsNanoseconds);
	const auto corroboratedStartupGap = MainThreadWorkInterval{
		.startedAt = QDateTime::fromString(u"2026-01-01T00:00:00.157Z"_q,
										   Qt::ISODateWithMs),
		.durationNanoseconds = 106'000'000,
		.mainThreadWorkNanoseconds = 23'495'000,
		.startedAtSteadyNanoseconds = 100'000'000,
	};
	const auto corroboratingStall = Core::UiStallWatchdog::StallEvidence{
		.startedAt = u"2026-01-01T00:00:00.155Z"_q,
		.postedAtSteadyNanoseconds = 98'000'000,
		.durationMilliseconds = 108,
		.durationNanoseconds = 108'000'000,
		.schedulerTrace = u"RRRRWWRRWWRRR"_q,
		.schedulerSampleOffsetsNanoseconds
		= {0, 9'000'000, 18'000'000, 27'000'000, 36'000'000, 45'000'000,
		   54'000'000, 63'000'000, 72'000'000, 81'000'000, 90'000'000,
		   99'000'000, 108'000'000},
	};
	const auto corroboratedStartupWork
		= EstimateStartupWork(corroboratedStartupGap, {},
							  std::vector<Core::UiStallWatchdog::StallEvidence>{
								  corroboratingStall,
							  },
							  {});
	const auto partialPingSchedulerOffsets = std::vector<qint64>{
		0,			10'000'000, 20'000'000, 30'000'000, 40'000'000,	 50'000'000,
		60'000'000, 70'000'000, 80'000'000, 90'000'000, 100'000'000,
	};
	const auto partialPingAcknowledgement
		= Core::UiStallWatchdog::PingAcknowledgementEvidence{
			.acknowledgedAt
			= corroboratedStartupGap.startedAt.addMSecs(99).toString(
				Qt::ISODateWithMs),
			.acknowledgedAtNanoseconds = 198'000'000,
			.responseNanoseconds = 100'000'000,
			.pingIntervalNanoseconds = 100'000'000,
			.sequence = 1,
			.postedAtSteadyNanoseconds = 98'000'000,
			.schedulerTrace = QString(11, QChar(u'R')),
			.schedulerSampleOffsetsNanoseconds = partialPingSchedulerOffsets,
			.schedulerTraceComplete = true,
	};
	auto partialPingStall = corroboratingStall;
	partialPingStall.startedAt
		= corroboratedStartupGap.startedAt.addMSecs(-2).toString(
			Qt::ISODateWithMs);
	partialPingStall.durationMilliseconds = 101;
	partialPingStall.durationNanoseconds = 101'000'000;
	partialPingStall.postedAtSteadyNanoseconds = 98'000'000;
	partialPingStall.schedulerTrace = QString(11, QChar(u'R'));
	partialPingStall.schedulerSampleOffsetsNanoseconds
		= partialPingSchedulerOffsets;
	auto partialPingSchedulerTimeline
		= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>();
	for (auto at = qint64(95'000'000); at <= 207'000'000; at += 1'000'000) {
		partialPingSchedulerTimeline.push_back({
			.sampledAtSteadyNanoseconds = at,
			.state = 'R',
		});
	}
	const auto partialPingAcknowledgementWindow = SchedulerTraceForInterval(
		corroboratedStartupGap,
		std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>{
			partialPingAcknowledgement,
		});
	const auto partialPingStallWindow
		= SchedulerTraceForInterval(corroboratedStartupGap, partialPingStall);
	const auto partialPingCorroboratedStalls = BuildCorroboratedStartupStalls(
		std::vector<MainThreadWorkInterval>{corroboratedStartupGap},
		std::vector<Core::UiStallWatchdog::StallEvidence>{partialPingStall});
	const auto partialPingStartupWork = EstimateStartupWork(
		corroboratedStartupGap,
		std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>{
			partialPingAcknowledgement,
		},
		std::vector<Core::UiStallWatchdog::StallEvidence>{partialPingStall},
		partialPingSchedulerTimeline);
	auto incompleteCorroboratingStall = corroboratingStall;
	incompleteCorroboratingStall.durationMilliseconds = 96;
	incompleteCorroboratingStall.durationNanoseconds = 96'000'000;
	incompleteCorroboratingStall.schedulerTrace.truncate(9);
	incompleteCorroboratingStall.schedulerSampleOffsetsNanoseconds.resize(9);
	const auto incompleteCorroboratedStartupWork
		= EstimateStartupWork(corroboratedStartupGap, {},
							  std::vector<Core::UiStallWatchdog::StallEvidence>{
								  incompleteCorroboratingStall,
							  },
							  {});
	auto overBudgetCorroboratingStall = corroboratingStall;
	overBudgetCorroboratingStall.schedulerTrace = QString(13, QChar(u'W'));
	const auto overBudgetCorroboratedStartupWork
		= EstimateStartupWork(corroboratedStartupGap, {},
							  std::vector<Core::UiStallWatchdog::StallEvidence>{
								  overBudgetCorroboratingStall,
							  },
							  {});
	const auto sparseStartupWindow = MainThreadWorkInterval{
		.durationNanoseconds = 225'000'000,
		.startedAtSteadyNanoseconds = 10'000'000,
	};
	const auto pendingCaptureTimeline = [](qint64 start) {
		auto result
			= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>();
		for (auto offset = qint64(0); offset <= 60'000'000;
			 offset += 10'000'000) {
			result.push_back({
				.sampledAtSteadyNanoseconds = start + offset,
				.state = 'W',
			});
		}
		return result;
	};
	const auto pendingFirstAccessWindow = MainThreadWorkInterval{
		.durationNanoseconds = 90'000'000,
		.mainThreadWorkNanoseconds = 1'000'000,
		.startedAtSteadyNanoseconds = 300'000'000,
	};
	const auto pendingFirstAccessTimeline = pendingCaptureTimeline(
		pendingFirstAccessWindow.startedAtSteadyNanoseconds);
	const auto pendingFirstAccessSamples = SchedulerTraceForInterval(
		pendingFirstAccessWindow, pendingFirstAccessTimeline);
	const auto pendingFirstAccessTimeoutSamples
		= MarkSchedulerTraceCapturePending(pendingFirstAccessSamples);
	const auto pendingFirstAccessEstimate = EstimateMainThreadWork(
		pendingFirstAccessWindow.mainThreadWorkNanoseconds,
		pendingFirstAccessWindow.durationNanoseconds,
		pendingFirstAccessTimeoutSamples);
	const auto pendingFirstAccessAssessment = AssessMainThreadWorkBudget(
		pendingFirstAccessEstimate,
		pendingFirstAccessWindow.mainThreadWorkNanoseconds,
		kMaxChatSwitchNanoseconds);
	auto pendingFirstAccessRun = MainThreadWorkBudgetRun();
	const auto pendingFirstAccessWithinBudget = pendingFirstAccessRun.Observe(
		pendingFirstAccessAssessment,
		pendingFirstAccessWindow.durationNanoseconds, kMaxChatSwitchNanoseconds,
		pendingFirstAccessWindow.startedAtSteadyNanoseconds);
	const auto pendingStartupWindow = MainThreadWorkInterval{
		.durationNanoseconds = 110'000'000,
		.mainThreadWorkNanoseconds = 1'000'000,
		.startedAtSteadyNanoseconds = 500'000'000,
	};
	const auto pendingStartupTimeline = pendingCaptureTimeline(
		pendingStartupWindow.startedAtSteadyNanoseconds);
	const auto pendingCaptureAcknowledgements = [](qint64 start) {
		return std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>{
			{
				.acknowledgedAtNanoseconds = start + 60'000'000,
				.sequence = 1,
				.postedAtSteadyNanoseconds = start,
				.schedulerTrace = u"WWWWWWW"_q,
				.schedulerSampleOffsetsNanoseconds
				= {0, 10'000'000, 20'000'000, 30'000'000, 40'000'000,
				   50'000'000, 60'000'000},
				.schedulerTraceComplete = true,
			},
			{
				.acknowledgedAtNanoseconds = start + 70'000'000,
				.sequence = 2,
				.postedAtSteadyNanoseconds = start + 60'000'000,
			},
		};
	};
	const auto pendingFirstAccessAcknowledgements
		= pendingCaptureAcknowledgements(
			pendingFirstAccessWindow.startedAtSteadyNanoseconds);
	const auto pendingAcknowledgementWindow = SchedulerTraceForInterval(
		pendingFirstAccessWindow, pendingFirstAccessAcknowledgements);
	const auto pendingStartupAcknowledgements = pendingCaptureAcknowledgements(
		pendingStartupWindow.startedAtSteadyNanoseconds);
	const auto pendingStartupWork = EstimateStartupWork(
		pendingStartupWindow, pendingStartupAcknowledgements, {},
		pendingStartupTimeline);
	const auto pendingStartupAssessment = AssessMainThreadWorkBudget(
		pendingStartupWork.estimate,
		pendingStartupWindow.mainThreadWorkNanoseconds,
		kMaxStartupHeartbeatThreadWorkNanoseconds);
	auto pendingStartupRun = MainThreadWorkBudgetRun();
	const auto pendingStartupWithinBudget = pendingStartupRun.Observe(
		pendingStartupAssessment, pendingStartupWindow.durationNanoseconds,
		kMaxStartupHeartbeatThreadWorkNanoseconds,
		pendingStartupWindow.startedAtSteadyNanoseconds);
	auto continuousSchedulerTimeline
		= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>();
	continuousSchedulerTimeline.reserve(228);
	continuousSchedulerTimeline.push_back({
		.sampledAtSteadyNanoseconds
		= sparseStartupWindow.startedAtSteadyNanoseconds - 1'000'000,
		.state = 'W',
	});
	for (auto offset = qint64(0); offset <= 225'000'000; offset += 1'000'000) {
		continuousSchedulerTimeline.push_back({
			.sampledAtSteadyNanoseconds
			= sparseStartupWindow.startedAtSteadyNanoseconds + offset,
			.state = 'R',
		});
	}
	continuousSchedulerTimeline.push_back({
		.sampledAtSteadyNanoseconds
		= sparseStartupWindow.startedAtSteadyNanoseconds
		  + sparseStartupWindow.durationNanoseconds + 1'000'000,
		.state = 'U',
	});
	const auto continuousTimelineWindow = SchedulerTraceForInterval(
		sparseStartupWindow, continuousSchedulerTimeline);
	const auto continuousTimelineEstimate = EstimateMainThreadWork(
		18'000'000, sparseStartupWindow.durationNanoseconds,
		continuousTimelineWindow.trace,
		continuousTimelineWindow.sampleOffsetsNanoseconds);
	const auto clusteredSchedulerTimeline
		= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>{
			{
				.sampledAtSteadyNanoseconds
				= sparseStartupWindow.startedAtSteadyNanoseconds,
				.state = 'R',
			},
			{
				.sampledAtSteadyNanoseconds
				= sparseStartupWindow.startedAtSteadyNanoseconds + 1'000'000,
				.state = 'R',
			},
			{
				.sampledAtSteadyNanoseconds
				= sparseStartupWindow.startedAtSteadyNanoseconds + 2'000'000,
				.state = 'R',
			},
			{
				.sampledAtSteadyNanoseconds
				= sparseStartupWindow.startedAtSteadyNanoseconds
				  + sparseStartupWindow.durationNanoseconds + 1'000'000,
				.state = 'R',
			},
	};
	const auto clusteredTimelineWindow = SchedulerTraceForInterval(
		sparseStartupWindow, clusteredSchedulerTimeline);
	const auto clusteredTimelineEstimate = EstimateMainThreadWork(
		18'000'000, sparseStartupWindow.durationNanoseconds,
		clusteredTimelineWindow.trace,
		clusteredTimelineWindow.sampleOffsetsNanoseconds);
	const auto completedWithoutTimelineCoverage = SchedulerTraceForInterval(
		sparseStartupWindow,
		std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>{
			{
				.sampledAtSteadyNanoseconds
				= sparseStartupWindow.startedAtSteadyNanoseconds
				  + sparseStartupWindow.durationNanoseconds + 1'000'000,
				.state = 'R',
			},
		});
	const auto completedWithoutTimelineCoverageEstimate
		= EstimateMainThreadWork(
			18'000'000, sparseStartupWindow.durationNanoseconds,
			completedWithoutTimelineCoverage.trace,
			completedWithoutTimelineCoverage.sampleOffsetsNanoseconds);
	auto sparseStartupAcknowledgements
		= std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>();
	sparseStartupAcknowledgements.reserve(sparseStartupOffsets.size());
	for (auto i = std::size_t(0); i != sparseStartupOffsets.size(); ++i) {
		const auto postedAt = sparseStartupWindow.startedAtSteadyNanoseconds
							  + sparseStartupOffsets[i];
		const auto acknowledgedAt
			= (i + 1 == sparseStartupOffsets.size())
				  ? (sparseStartupWindow.startedAtSteadyNanoseconds
					 + sparseStartupWindow.durationNanoseconds + 1'000'000)
				  : (postedAt + 1'000'000);
		sparseStartupAcknowledgements.push_back({
			.acknowledgedAtNanoseconds = acknowledgedAt,
			.sequence = i + 1,
			.postedAtSteadyNanoseconds = postedAt,
			.schedulerTrace = QString(sparseStartupTrace.mid(qsizetype(i), 1)),
			.schedulerSampleOffsetsNanoseconds = {0},
			.schedulerTraceComplete = true,
		});
	}
	const auto sparseStartupCapture = SchedulerTraceForInterval(
		sparseStartupWindow, sparseStartupAcknowledgements);
	const auto sparseStartupCaptureEstimate = EstimateMainThreadWork(
		18'000'000, sparseStartupWindow.durationNanoseconds,
		sparseStartupCapture.trace,
		sparseStartupCapture.sampleOffsetsNanoseconds);
	const auto uncapturedWindow = SchedulerTraceForInterval(
		acknowledgementWindow,
		std::vector<Core::UiStallWatchdog::PingAcknowledgementEvidence>());
	const auto incompleteWindow = SchedulerTraceForInterval(
		acknowledgementWindow,
		{
			{
				.acknowledgedAtNanoseconds = 22'000'000,
				.sequence = 2,
				.postedAtSteadyNanoseconds = 16'000'000,
				.schedulerTrace = QString(7, QChar(u'R')),
				.schedulerSampleOffsetsNanoseconds = acknowledgementSamples,
			},
		});
	const auto completedWithoutTraceWindow = SchedulerTraceForInterval(
		acknowledgementWindow, {
								   {
									   .acknowledgedAtNanoseconds = 14'000'000,
									   .sequence = 1,
									   .postedAtSteadyNanoseconds = 8'000'000,
									   .schedulerTrace = u"none"_q,
									   .schedulerTraceComplete = true,
								   },
							   });
	auto callbackEstimate = qint64(0);
	AccumulateMainThreadWorkEstimate(callbackEstimate, 20'000'000);
	AccumulateMainThreadWorkEstimate(callbackEstimate, -1);
	AccumulateMainThreadWorkEstimate(callbackEstimate, 12'000'000);
	return (gap25.blockedNanoseconds == 0)
		   && (gap25.estimatedWorkNanoseconds == 0)
		   && (gap26.blockedNanoseconds == -1)
		   && (gap26.estimatedWorkNanoseconds == 104'000'000)
		   && (waitingEnd.blockedNanoseconds == 25'000'000)
		   && (waitingEnd.estimatedWorkNanoseconds == 25'000'000)
		   && (uninterruptibleMiddle.blockedNanoseconds == 50'000'000)
		   && (uninterruptibleMiddle.estimatedWorkNanoseconds == 50'000'000)
		   && (uncoveredEdges.blockedNanoseconds == 25'000'000)
		   && (uncoveredEdges.estimatedWorkNanoseconds == 25'000'000)
		   && (uncoveredEdge26.blockedNanoseconds == -1)
		   && (uncoveredEdge26.estimatedWorkNanoseconds == 100'000'000)
		   && (blocked.blockedNanoseconds == 101'000'000)
		   && (blocked.estimatedWorkNanoseconds == 101'000'000)
		   && !MainThreadWorkEstimateWithinBudget(
			   0, 101'000'000, QString(int(startupOffsets.size()), QChar(u'W')),
			   startupOffsets, 100'000'000)
		   && (runnable.blockedNanoseconds == 0)
		   && (runnable.estimatedWorkNanoseconds == 18'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, 225'000'000,
			   QString(int(switchOffsets.size()), QChar(u'R')), switchOffsets,
			   kMaxChatSwitchNanoseconds)
		   && (unknownState.blockedNanoseconds == -1)
		   && (unknownState.estimatedWorkNanoseconds == 225'000'000)
		   && !unknownStateAssessment.schedulerEvidenceAvailable
		   && (unknownStateAssessment.workNanoseconds == 225'000'000)
		   && !unknownStateAssessment.withinBudget
		   && !MainThreadWorkEstimateWithinBudget(
			   18'000'000, 225'000'000,
			   QString(int(switchOffsets.size()), QChar(u'?')), switchOffsets,
			   100'000'000)
		   && (partiallyUnknownState.blockedNanoseconds == -1)
		   && (partiallyUnknownState.estimatedWorkNanoseconds == 225'000'000)
		   && (negativeOffset.blockedNanoseconds == -1)
		   && (negativeOffset.estimatedWorkNanoseconds == 225'000'000)
		   && !MainThreadWorkEstimateWithinBudget(18'000'000, 225'000'000,
												  blockedTailTrace,
												  switchOffsets, 100'000'000)
		   && (blockedTail.blockedNanoseconds == blockedTailNanoseconds)
		   && (blockedTail.estimatedWorkNanoseconds
			   == 18'000'000 + blockedTailNanoseconds)
		   && (clustered.blockedNanoseconds == -1)
		   && (clustered.estimatedWorkNanoseconds == 200'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   0, 200'000'000, u"RRR"_q, {0, 1'000'000, 2'000'000}, 100'000'000)
		   && (uncoveredMiddle.blockedNanoseconds == -1)
		   && (uncoveredMiddle.estimatedWorkNanoseconds == 200'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   0, 200'000'000, QString(5, QChar(u'R')),
			   {0, 5'000'000, 10'000'000, 190'000'000, 200'000'000},
			   100'000'000)
		   && (uncoveredWaitingGap.blockedNanoseconds == -1)
		   && (uncoveredWaitingGap.estimatedWorkNanoseconds == 200'000'000)
		   && (uncoveredUninterruptibleGap.blockedNanoseconds == -1)
		   && (uncoveredUninterruptibleGap.estimatedWorkNanoseconds
			   == 200'000'000)
		   && (uncoveredUnknownGap.blockedNanoseconds == -1)
		   && (uncoveredUnknownGap.estimatedWorkNanoseconds == 200'000'000)
		   && (uncoveredRunnableGap.blockedNanoseconds == -1)
		   && (uncoveredRunnableGap.estimatedWorkNanoseconds == 200'000'000)
		   && !uncoveredWaitingGapAssessment.schedulerEvidenceAvailable
		   && (uncoveredWaitingGapAssessment.workNanoseconds == 200'000'000)
		   && !uncoveredWaitingGapAssessment.withinBudget
		   && !MainThreadWorkEstimateWithinBudget(
			   1'000'000, 200'000'000, u"RW"_q, {0, 30'000'000}, 100'000'000)
		   && !uncoveredUninterruptibleGapAssessment.schedulerEvidenceAvailable
		   && (uncoveredUninterruptibleGapAssessment.workNanoseconds
			   == 200'000'000)
		   && !uncoveredUninterruptibleGapAssessment.withinBudget
		   && !MainThreadWorkEstimateWithinBudget(
			   1'000'000, 200'000'000, u"RU"_q, {0, 30'000'000}, 100'000'000)
		   && !uncoveredUnknownGapAssessment.schedulerEvidenceAvailable
		   && (uncoveredUnknownGapAssessment.workNanoseconds == 200'000'000)
		   && !uncoveredUnknownGapAssessment.withinBudget
		   && !MainThreadWorkEstimateWithinBudget(
			   1'000'000, 200'000'000, u"R?"_q, {0, 30'000'000}, 100'000'000)
		   && !uncoveredRunnableGapAssessment.schedulerEvidenceAvailable
		   && (uncoveredRunnableGapAssessment.workNanoseconds == 1'000'000)
		   && uncoveredRunnableGapAssessment.withinBudget
		   && MainThreadWorkEstimateWithinBudget(
			   1'000'000, 200'000'000, u"RR"_q, {0, 30'000'000}, 100'000'000)
		   && !uncoveredWaitingGapWithinBudget
		   && !uncoveredWaitingGapRun.WithinBudget()
		   && !uncoveredUninterruptibleGapWithinBudget
		   && !uncoveredUninterruptibleGapRun.WithinBudget()
		   && !uncoveredUnknownGapWithinBudget
		   && !uncoveredUnknownGapRun.WithinBudget()
		   && !uncoveredRunnableGapWithinBudget
		   && uncoveredRunnableGapRun.WithinBudget()
		   && !Core::UiStallWatchdog::SchedulerTraceCoversDuration(
			   u"RRR"_q, {0, 1'000'000, 2'000'000}, 200'000'000)
		   && (sparseStartup.blockedNanoseconds == 50'000'000)
		   && (sparseStartup.estimatedWorkNanoseconds == 68'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, 225'000'000, sparseStartupTrace,
			   sparseStartupOffsets, 100'000'000)
		   && (sixMillisecondGap.blockedNanoseconds == 3'000'000)
		   && (sixMillisecondGap.estimatedWorkNanoseconds == 21'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, 225'000'000,
			   QString(int(sixMillisecondGapOffsets.size()), QChar(u'R')),
			   sixMillisecondGapOffsets, 100'000'000)
		   && (sparseBlockedTail.blockedNanoseconds == -1)
		   && (sparseBlockedTail.estimatedWorkNanoseconds == 225'000'000)
		   && (sparseBlockedTailAssessment.workNanoseconds == 225'000'000)
		   && !sparseBlockedTailAssessment.withinBudget
		   && !sparseBlockedTailWithinBudget
		   && !sparseBlockedTailRun.WithinBudget()
		   && !MainThreadWorkEstimateWithinBudget(
			   18'000'000, 225'000'000, u"RRRW"_q, sparseBlockedTailOffsets,
			   100'000'000)
		   && !MainThreadWorkEstimateWithinBudget(
			   52'107'000, 227'000'000,
			   QString(int(slowSwitchOffsets.size()), QChar(u'R')),
			   slowSwitchOffsets, kMaxChatSwitchNanoseconds)
		   && (initialSelectionOverBudget.estimatedWorkNanoseconds
			   == 52'107'000)
		   && !continuousTimelineWindow.capturePending
		   && (continuousTimelineWindow.trace.size() == 226)
		   && (continuousTimelineEstimate.blockedNanoseconds == 0)
		   && (continuousTimelineEstimate.estimatedWorkNanoseconds
			   == 18'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, sparseStartupWindow.durationNanoseconds,
			   continuousTimelineWindow.trace,
			   continuousTimelineWindow.sampleOffsetsNanoseconds,
			   kMaxChatSwitchNanoseconds)
		   && !clusteredTimelineWindow.capturePending
		   && (clusteredTimelineEstimate.blockedNanoseconds == -1)
		   && (clusteredTimelineEstimate.estimatedWorkNanoseconds
			   == sparseStartupWindow.durationNanoseconds)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, sparseStartupWindow.durationNanoseconds,
			   clusteredTimelineWindow.trace,
			   clusteredTimelineWindow.sampleOffsetsNanoseconds, 100'000'000)
		   && !completedWithoutTimelineCoverage.capturePending
		   && completedWithoutTimelineCoverage.trace.isEmpty()
		   && (completedWithoutTimelineCoverageEstimate.blockedNanoseconds
			   == -1)
		   && (completedWithoutTimelineCoverageEstimate.estimatedWorkNanoseconds
			   == sparseStartupWindow.durationNanoseconds)
		   && (boundedSwitch.estimatedWorkNanoseconds == 45'500'000)
		   && MainThreadWorkEstimateWithinBudget(
			   45'500'000, 227'000'000,
			   QString(int(slowSwitchOffsets.size()), QChar(u'R')),
			   slowSwitchOffsets, kMaxChatSwitchNanoseconds)
		   && !MainThreadWorkEstimateWithinBudget(
			   52'107'000, 227'000'000,
			   QString(int(slowSwitchOffsets.size()), QChar(u'R')),
			   slowSwitchOffsets, kMaxChatSwitchNanoseconds)
		   && Core::UiStallWatchdog::SchedulerTraceCoversDuration(
			   capturedWindow.trace, capturedWindow.sampleOffsetsNanoseconds,
			   acknowledgementWindow.durationNanoseconds)
		   && (capturedWindowEstimate.estimatedWorkNanoseconds == 18'000'000)
		   && !corroboratedStartupWork.schedulerSamples.capturePending
		   && (corroboratedStartupWork.estimate.estimatedWorkNanoseconds
			   == 77'495'000)
		   && partialPingAcknowledgementWindow.capturePending
		   && partialPingStallWindow.capturePending
		   && (partialPingCorroboratedStalls.size() == 1)
		   && (CountUncoveredStartupHeartbeatGaps(
				   std::vector<MainThreadWorkInterval>{corroboratedStartupGap},
				   partialPingCorroboratedStalls,
				   std::vector<
					   Core::UiStallWatchdog::PingAcknowledgementEvidence>{
					   partialPingAcknowledgement,
				   })
			   == 0)
		   && !partialPingStartupWork.schedulerSamples.capturePending
		   && partialPingStartupWork.schedulerSamples.before
		   && (partialPingStartupWork.schedulerSamples.before->state == 'R')
		   && (partialPingStartupWork.schedulerSamples.before
				   ->distanceNanoseconds
			   == 1'000'000)
		   && partialPingStartupWork.schedulerSamples.after
		   && (partialPingStartupWork.schedulerSamples.after->state == 'R')
		   && (partialPingStartupWork.schedulerSamples.after
				   ->distanceNanoseconds
			   == 1'000'000)
		   && (partialPingStartupWork.estimate.estimatedWorkNanoseconds
			   == 23'495'000)
		   && MainThreadEstimatedWorkWithinBudget(
			   partialPingStartupWork.estimate.estimatedWorkNanoseconds,
			   kMaxStartupHeartbeatThreadWorkNanoseconds)
		   && incompleteCorroboratedStartupWork.schedulerSamples.capturePending
		   && (incompleteCorroboratedStartupWork.estimate
				   .estimatedWorkNanoseconds
			   == corroboratedStartupGap.durationNanoseconds)
		   && (overBudgetCorroboratedStartupWork.estimate
				   .estimatedWorkNanoseconds
			   == corroboratedStartupGap.durationNanoseconds)
		   && !MainThreadEstimatedWorkWithinBudget(
			   overBudgetCorroboratedStartupWork.estimate
				   .estimatedWorkNanoseconds,
			   100'000'000)
		   && !sparseStartupCapture.capturePending
		   && (sparseStartupCapture.trace == sparseStartupTrace)
		   && (sparseStartupCaptureEstimate.blockedNanoseconds == 50'000'000)
		   && (sparseStartupCaptureEstimate.estimatedWorkNanoseconds
			   == 68'000'000)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, sparseStartupWindow.durationNanoseconds,
			   sparseStartupCapture.trace,
			   sparseStartupCapture.sampleOffsetsNanoseconds, 100'000'000)
		   && uncapturedWindow.capturePending
		   && pendingFirstAccessTimeoutSamples.capturePending
		   && (pendingFirstAccessTimeoutSamples.trace == u"WWWWWWW"_q)
		   && (pendingFirstAccessTimeoutSamples.sampleOffsetsNanoseconds.back()
			   == 60'000'000)
		   && !pendingFirstAccessAssessment.schedulerEvidenceAvailable
		   && (pendingFirstAccessAssessment.workNanoseconds == 90'000'000)
		   && !pendingFirstAccessAssessment.withinBudget
		   && !MainThreadWorkBudgetIsUntracedWallOverrun(
			   pendingFirstAccessAssessment, 90'000'000,
			   kMaxChatSwitchNanoseconds)
		   && !pendingFirstAccessWithinBudget
		   && !pendingFirstAccessRun.WithinBudget()
		   && pendingAcknowledgementWindow.capturePending
		   && (pendingAcknowledgementWindow.trace == u"WWWWWWW"_q)
		   && (pendingAcknowledgementWindow.sampleOffsetsNanoseconds.back()
			   == 60'000'000)
		   && pendingStartupWork.schedulerSamples.capturePending
		   && (pendingStartupWork.schedulerSamples.trace == u"WWWWWWW"_q)
		   && (pendingStartupAssessment.workNanoseconds == 110'000'000)
		   && !pendingStartupAssessment.withinBudget
		   && !pendingStartupWithinBudget && !pendingStartupRun.WithinBudget()
		   && (incompleteWindow.trace == QString(5, QChar(u'R')))
		   && incompleteWindow.capturePending
		   && completedWithoutTraceWindow.trace.isEmpty()
		   && completedWithoutTraceWindow.capturePending
		   && (noSamples.blockedNanoseconds == -1)
		   && (noSamples.estimatedWorkNanoseconds == 101'000'000)
		   && !runnerSchedulingNoiseAssessment.schedulerEvidenceAvailable
		   && (runnerSchedulingNoiseAssessment.workNanoseconds == 1'138'000)
		   && runnerSchedulingNoiseAssessment.withinBudget
		   && missingTraceLongWallAssessment.withinBudget
		   && !MainThreadWorkBudgetEvidenceWithinBudget(
			   missingTraceLongWallAssessment, 200'000'000, 100'000'000)
		   && !missingTraceCpuStallAssessment.schedulerEvidenceAvailable
		   && (missingTraceCpuStallAssessment.workNanoseconds == 101'000'000)
		   && !missingTraceCpuStallAssessment.withinBudget
		   && !MainThreadWorkBudgetEvidenceWithinBudget(
			   missingTraceInitialSelectionAssessment, 135'000'000,
			   kMaxChatSwitchNanoseconds)
		   && !MainThreadWorkBudgetIsUntracedWallOverrun(
			   missingTraceInitialSelectionAssessment, 135'000'000,
			   kMaxChatSwitchNanoseconds)
		   && !missingTraceHighCpuInitialSelectionGateWithinBudget
		   && !untracedInitialSelectionWithHighCpu.WithinBudget()
		   && (missingTraceLowCpuInitialSelectionAssessment.workNanoseconds
			   == 1'138'000)
		   && !missingTraceLowCpuInitialSelectionGateWithinBudget
		   && oneUntracedWallOverrun.WithinBudget()
		   && overlappingUntracedWallOverruns.WithinBudget()
		   && firstDialogsRunnerPause.WithinBudget()
		   && !missingTraceFirstDialogsGateWithinBudget
		   && !twoUntracedWallOverruns.WithinBudget()
		   && !tracedBlockedRun.WithinBudget()
		   && !untracedCpuStallRun.WithinBudget()
		   && !blockedSelectionAssessment.withinBudget
		   && MainThreadCpuWorkWithinBudget(1'000'000,
											kMaxChatSwitchNanoseconds)
		   && blockedStartupAssessment.schedulerEvidenceAvailable
		   && (blockedStartupAssessment.workNanoseconds == 101'000'000)
		   && !blockedStartupAssessment.withinBudget
		   && blockedSelectionAssessment.schedulerEvidenceAvailable
		   && (blockedSelectionAssessment.workNanoseconds == 60'000'000)
		   && !blockedSelectionAssessment.withinBudget
		   && MainThreadWorkEstimateWithinBudget(0, 101'000'000, u"none"_q, {},
												 100'000'000)
		   && (noInWindowSamples.blockedNanoseconds == -1)
		   && (noInWindowSamples.estimatedWorkNanoseconds == 225'000'000)
		   && (bracketedEstimate.estimatedWorkNanoseconds == 45'000'000)
		   && (waitingBeforeEstimate.estimatedWorkNanoseconds == 50'000'000)
		   && (waitingAfterEstimate.estimatedWorkNanoseconds == 50'000'000)
		   && (edge25Estimate.estimatedWorkNanoseconds == 45'000'000)
		   && (edge26Estimate.blockedNanoseconds == -1)
		   && (edge26Estimate.estimatedWorkNanoseconds == 60'000'000)
		   && (unknownBeforeEstimate.blockedNanoseconds == -1)
		   && (unknownBeforeEstimate.estimatedWorkNanoseconds == 60'000'000)
		   && (withoutBoundaries.estimatedWorkNanoseconds == 55'000'000)
		   && (overCpuBudget.estimatedWorkNanoseconds == 52'000'000)
		   && (overlappingSampleIntervals.blockedNanoseconds == 42'143'125)
		   && (overlappingSampleIntervals.estimatedWorkNanoseconds
			   == 43'293'250)
		   && MainThreadEstimatedWorkWithinBudget(
			   overlappingSampleIntervals.estimatedWorkNanoseconds,
			   kMaxChatSwitchNanoseconds)
		   && (cpuOverlapEstimate.blockedNanoseconds == 35'000'000)
		   && (cpuOverlapEstimate.estimatedWorkNanoseconds == 75'000'000)
		   && (delayedCpuAccountingEstimate.blockedNanoseconds == 5'000'000)
		   && (delayedCpuAccountingEstimate.estimatedWorkNanoseconds
			   == 53'000'000)
		   && !MainThreadEstimatedWorkWithinBudget(
			   delayedCpuAccountingEstimate.estimatedWorkNanoseconds,
			   kMaxChatSwitchNanoseconds)
		   && (sparseCpuEstimate.blockedNanoseconds == -1)
		   && (sparseCpuEstimate.estimatedWorkNanoseconds == 65'000'000)
		   && (cpuOverWall.estimatedWorkNanoseconds >= 52'000'000)
		   && (nearBudgetMissingScheduler.estimatedWorkNanoseconds
			   == 50'010'000)
		   && !MainThreadEstimatedWorkWithinBudget(
			   nearBudgetMissingScheduler.estimatedWorkNanoseconds,
			   kMaxChatSwitchNanoseconds)
		   && (nearBudgetIncompleteScheduler.blockedNanoseconds == -1)
		   && (nearBudgetIncompleteScheduler.estimatedWorkNanoseconds
			   == 50'010'000)
		   && !MainThreadEstimatedWorkWithinBudget(
			   nearBudgetIncompleteScheduler.estimatedWorkNanoseconds,
			   kMaxChatSwitchNanoseconds)
		   && MainThreadWorkEstimateWithinBudget(
			   18'000'000, 225'000'000, u"RRR"_q,
			   {226'000'000, 227'000'000, 228'000'000}, 100'000'000)
		   && (blockedAttachMenuCallback.estimatedWorkNanoseconds > 50'000'000)
		   && !MainThreadWorkEstimateWithinBudget(
			   12'000'000, 200'000'000,
			   QString(int(callbackOffsets.size()), QChar(u'W')),
			   callbackOffsets, 50'000'000)
		   && (unmeasuredAttachMenuCallback.estimatedWorkNanoseconds
			   == 200'000'000)
		   && !MainThreadEstimatedWorkWithinBudget(
			   unmeasuredAttachMenuCallback.estimatedWorkNanoseconds,
			   50'000'000)
		   && (callbackEstimate == -1)
		   && !MainThreadEstimatedWorkWithinBudget(callbackEstimate,
												   50'000'000);
}

[[maybe_unused, nodiscard]] bool
SchedulerEvidenceDiagnosticsRegressionPasses() {
	const auto startedAt = QDateTime::fromString(u"2026-11-09T00:00:00.000Z"_q,
												 Qt::ISODateWithMs);
	const auto intervals = std::vector<MainThreadWorkInterval>{
		{
			startedAt,
			92'000'000,
			12'000'000,
			30'000'000,
			u"first hover callback"_q,
		},
		{
			startedAt.addSecs(1),
			92'000'000,
			12'000'000,
			30'000'000,
			u"uncached peer callback"_q,
		},
	};
	const auto records = std::vector<Core::UiStallWatchdog::StallEvidence>{
		{
			.startedAt = u"invalid timestamp"_q,
			.durationMilliseconds = 92,
			.schedulerTrace = QString(18, QChar(u'R')),
		},
		{
			.startedAt = startedAt.toString(Qt::ISODateWithMs),
			.durationMilliseconds = 92,
			.schedulerTrace = QString(4, QChar(u'R')),
		},
	};
	const auto matches
		= std::vector<std::optional<Core::UiStallWatchdog::StallEvidence>>{
			FindMatchingMainThreadWorkEvidence(intervals[0], records,
											   kMaxChatSwitchNanoseconds, 10),
			FindMatchingMainThreadWorkEvidence(intervals[1], records,
											   kMaxChatSwitchNanoseconds, 10),
	};
	const auto diagnostics = BuildSchedulerEvidenceDiagnostics(
		records, intervals, matches, kMaxChatSwitchNanoseconds,
		kMaxChatSwitchNanoseconds,
		kMaxSchedulerProofOtherThreadWorkNanoseconds);
	return matches[0] && !matches[1]
		   && (diagnostics.skippedEvidenceRecords == 1)
		   && (diagnostics.unmatchedCallbacks == 1)
		   && (diagnostics.callbacksWithoutProof == 2)
		   && diagnostics.callbackNamesWithoutProof.contains(
			   u"first hover callback"_q)
		   && diagnostics.callbackNamesWithoutProof.contains(
			   u"uncached peer callback"_q);
}

[[nodiscard]] bool MainThreadCpuWorkWithinBudget(qint64 workNanoseconds,
												 qint64 budgetNanoseconds) {
	return (workNanoseconds >= 0) && (workNanoseconds < budgetNanoseconds);
}

struct CacheChatSwitchRegressionResult final {
	int attachMenuBotCount = 0;
	int reactions = 0;
	int hydratedDocuments = 0;
	int chatSwitches = 0;
	int cachedDocuments = 0;
	qint64 maxHydrationNanoseconds = -1;
	qint64 maxHydrationMainThreadWorkNanoseconds = -1;
	qint64 minimizedSwitchNanoseconds = -1;
	qint64 maxChatSwitchNanoseconds = -1;
	qint64 maxChatSwitchMainThreadWorkNanoseconds = -1;
	qint64 maxRecurringChatSwitchMainThreadWorkNanoseconds = -1;
	qint64 maxChatSwitchEstimatedWorkNanoseconds = -1;
	qint64 maxRecurringChatSwitchEstimatedWorkNanoseconds = -1;
	int maxChatSwitchIndex = -1;
	qint64 maxChatSwitchPeerId = -1;
	qint64 initialHistorySelectionNanoseconds = -1;
	qint64 initialHistorySelectionMainThreadWorkNanoseconds = -1;
	qint64 initialHistorySelectionBlockedNanoseconds = -1;
	qint64 initialHistorySelectionEstimatedWorkNanoseconds = -1;
	QString initialHistorySelectionSchedulerTrace;
	std::vector<qint64>
		initialHistorySelectionSchedulerSampleOffsetsNanoseconds;
	qint64 initialHistorySelectionPeerId = -1;
	qint64 attachMenuFirstHoverNanoseconds = -1;
	qint64 attachMenuHoverNanoseconds = -1;
	qint64 attachMenuHoverCallbackWallNanoseconds = -1;
	qint64 attachMenuInvalidationHoverNanoseconds = -1;
	qint64 attachMenuUncachedPeerNanoseconds = -1;
	qint64 attachMenuFirstHoverCallbackCpuNanoseconds = -1;
	qint64 attachMenuInvalidationCallbackCpuNanoseconds = -1;
	qint64 attachMenuUncachedPeerCallbackCpuNanoseconds = -1;
	qint64 attachMenuFirstHoverCallbackWallNanoseconds = -1;
	qint64 attachMenuInvalidationCallbackWallNanoseconds = -1;
	qint64 attachMenuUncachedPeerCallbackWallNanoseconds = -1;
	qint64 attachMenuFirstHoverEstimatedWorkNanoseconds = -1;
	qint64 attachMenuHoverEstimatedWorkNanoseconds = -1;
	qint64 attachMenuInvalidationEstimatedWorkNanoseconds = -1;
	qint64 attachMenuUncachedPeerEstimatedWorkNanoseconds = -1;
	qint64 maxStallNanoseconds = -1;
	int schedulerEvidenceSkippedRecords = 0;
	int schedulerEvidenceUnmatchedCallbacks = 0;
	int schedulerEvidenceCallbacksWithoutProof = 0;
	QString schedulerEvidenceCallbackNamesWithoutProof;
	int attachMenuUncachedDeferredFailures = 0;
	int attachMenuUncachedMissingBotFailures = 0;
	int attachMenuUncachedBuildCountFailures = 0;
	bool minimizedRestore = false;
	bool initialHistoryWindowActivated = false;
	bool chatSwitchWindowsActivated = true;
	bool historyScaleInvalidationRebuilt = false;
	bool historyChatModeInvalidationRebuilt = false;
	bool chatSwitchComposeUiReused = false;
	bool historyChatModeInitiallyWide = false;
	bool historyChatModeChangedWhileHidden = false;
	bool historyChatModeLayoutWideAfter = false;
	int historyChatModeResizeCountBefore = -1;
	int historyChatModeResizeCountAfter = -1;
	int historyChatModeWindowWidthForWide = -1;
	int historyChatModeHistoryWidthForWide = -1;
	bool historyChatModeWindowWasMaximized = false;
	bool chatSwitchTransitionsSettled = true;
	bool initialHistorySelectionWithinBudget = false;
	bool initialHistorySelectionSchedulerPreemptionProven = false;
	bool dialogHistoriesReady = false;
	bool syntheticHistoriesReady = false;
	bool attachMenuCacheReused = false;
	bool attachMenuInvalidationRebuilt = false;
	bool attachMenuBuildDeferredUntilHover = false;
	bool attachMenuCacheBounded = false;
	bool pendingRevealStartedAfterControlsGeometry = false;
	bool fieldAutocompleteSuggestionsReady = false;
	bool menuCommandsShownWhileFieldUnfocused = false;
	bool botCommandsShownWhileFieldUnfocused = false;
	bool attachMenuUncachedPeersReady = false;
	bool chatSwitchWorkWithinBudget = false;
	bool chatSwitchSchedulerPreemptionProven = false;
	bool hydrationSchedulerPreemptionProven = false;
	bool attachMenuSchedulerPreemptionProven = false;
	bool passed = false;
};

struct CacheReactionProbe final {
	std::array<DocumentData *, 4> documents = {};
	bool active = false;
};

[[nodiscard]] bool ContactStatusRequestTextRegressionPasses(
	not_null<Window::SessionController *> controller) {
	const auto user
		= controller->session().data().processUsers(MTP_vector<MTPUser>(
			{RegressionUser(UserId(1'050'080), false, u"1050080"_q, false)}));
	if (!user) {
		return false;
	}
	user->setBarSettings(PeerBarSettings());
	auto parent = Ui::RpWidget(controller->widget().get());
	auto status = HistoryView::ContactStatus(controller, &parent, user, false);
	parent.resize(500, 300);
	parent.show();
	Ui::SendPendingMoveResizeEvents(&parent);
	const auto botPhotoLabel = [](QWidget &root) -> Ui::FlatLabel * {
		for (const auto child : root.findChildren<QWidget *>()) {
			if (const auto label = dynamic_cast<Ui::FlatLabel *>(child)) {
				if (&label->st() == &st::historySetBotPhotoLabel) {
					return label;
				}
			}
		}
		return nullptr;
	};
	const auto botPhotoDeferred = !botPhotoLabel(parent);
	const auto requestLabel = [](QWidget &root) -> Ui::FlatLabel * {
		for (const auto child : root.findChildren<QWidget *>()) {
			if (const auto label = dynamic_cast<Ui::FlatLabel *>(child)) {
				if (&label->st() == &st::historyContactStatusLabel) {
					return label;
				}
			}
		}
		return nullptr;
	};
	const auto controlsDeferred = !requestLabel(parent);
	if (!controlsDeferred) {
		std::fprintf(stderr, "Contact status fixture: controls_deferred=%d.\n",
					 controlsDeferred);
		return false;
	}
	status.show();
	user->setBarSettings(PeerBarSettings(PeerBarSetting::RequestChat));
	const auto groupReady = WaitForRegressionCondition(
		[&] {
			const auto label = requestLabel(parent);
			return label && !label->accessibilityName().isEmpty();
		},
		1000);
	const auto group = requestLabel(parent);
	const auto groupText = group ? group->accessibilityName() : QString();
	const auto requestButton = [&] {
		for (const auto child : parent.findChildren<QWidget *>()) {
			const auto button = dynamic_cast<Ui::RippleButton *>(child);
			if (button && !button->isHidden() && button->isEnabled()) {
				return button;
			}
		}
		return static_cast<Ui::RippleButton *>(nullptr);
	}();
	for (auto i = 0; i < 8 && controller->window().isLayerShown(); ++i) {
		controller->window().hideLayer(anim::type::instant);
	}
	const auto noLayerBeforeRequest = !controller->window().isLayerShown();
	auto requestInfoDialogOpened = false;
	const auto requestButtonSized = WaitForRegressionCondition(
		[&] {
			return requestButton && (requestButton->width() > 0)
				   && (requestButton->height() > 0);
		},
		1000);
	if (requestButtonSized && noLayerBeforeRequest) {
		Test::Click(requestButton);
		requestInfoDialogOpened = WaitForRegressionCondition(
			[&] { return controller->window().isLayerShown(); }, 1000);
		if (requestInfoDialogOpened) {
			controller->window().hideLayer(anim::type::instant);
		}
	}
	user->setBarSettings(PeerBarSetting::RequestChat
						 | PeerBarSetting::RequestChatIsBroadcast);
	const auto channelReady = WaitForRegressionCondition(
		[&] {
			const auto label = requestLabel(parent);
			return label && !label->accessibilityName().isEmpty()
				   && (label->accessibilityName() != groupText);
		},
		1000);
	const auto bot = controller->session().data().processUsers(
		MTP_vector<MTPUser>({RegressionBotUser(UserId(1'050'081))}));
	if (!bot || !bot->botInfo) {
		return false;
	}
	bot->botInfo->canEditInformation = true;
	bot->setBotManagerId(controller->session().userId());
	bot->setBarSettings(PeerBarSettings());
	auto botParent = Ui::RpWidget(controller->widget().get());
	auto botStatus
		= HistoryView::ContactStatus(controller, &botParent, bot, false);
	botStatus.show();
	const auto botPhotoReady = WaitForRegressionCondition(
		[&] {
			const auto label = botPhotoLabel(botParent);
			return label && !label->isHidden()
				   && !label->accessibilityName().isEmpty();
		},
		1000);
	if (!groupReady || !requestInfoDialogOpened || !channelReady
		|| !botPhotoDeferred || !botPhotoReady) {
		std::fprintf(
			stderr,
			"Contact status fixture: group=%d request_info=%d request_button="
			"%d request_size=%dx%d no_layer_before=%d channel=%d "
			"controls_deferred=%d photo_deferred=%d photo_ready=%d.\n",
			groupReady, requestInfoDialogOpened, bool(requestButton),
			requestButton ? requestButton->width() : -1,
			requestButton ? requestButton->height() : -1, noLayerBeforeRequest,
			channelReady, controlsDeferred, botPhotoDeferred, botPhotoReady);
	}
	return groupReady && requestInfoDialogOpened && channelReady
		   && controlsDeferred && botPhotoDeferred && botPhotoReady;
}

[[nodiscard]] bool
EmojiSuggestionsEditOriginRegressionPasses(not_null<HistoryWidget *> widget,
										   not_null<History *> history) {
	if (widget->history() != history.get()) {
		return false;
	}
	auto &settings = Core::App().settings();
	const auto oldSuggest = settings.suggestEmoji();
	const auto oldAnimated = settings.suggestAnimatedEmoji();
	settings.setSuggestEmoji(true);
	settings.setSuggestAnimatedEmoji(true);
	const auto previousDraft = history->localDraft(MsgId(), PeerId());
	auto savedDraft = previousDraft
						  ? std::make_unique<Data::Draft>(*previousDraft)
						  : nullptr;
	const auto clipboard = QGuiApplication::clipboard();
	auto savedClipboard = std::make_unique<QMimeData>();
	if (const auto source = clipboard->mimeData()) {
		for (const auto &format : source->formats()) {
			savedClipboard->setData(format, source->data(format));
		}
	}
	const auto restore = gsl::finally([&] {
		widget->setDraftTextForRegressionTest(QString());
		widget->hideFieldAutocompleteForRegressionTest();
		if (savedDraft) {
			history->setLocalDraft(std::move(savedDraft));
		} else {
			history->clearLocalDraft(MsgId(), PeerId());
		}
		settings.setSuggestEmoji(oldSuggest);
		settings.setSuggestAnimatedEmoji(oldAnimated);
		clipboard->setMimeData(savedClipboard.release());
	});
	const auto reset = [&] {
		widget->setDraftTextForRegressionTest(QString());
		widget->hideFieldAutocompleteForRegressionTest();
		widget->clearFieldFocusForRegressionTest();
		widget->resetFieldAutocompleteForRegressionTest();
		QCoreApplication::processEvents();
	};
	reset();
	auto draft = std::make_unique<Data::Draft>();
	draft->textWithTags.text = u":smil"_q;
	draft->cursor = MessageCursor(5, 5, 0);
	history->setLocalDraft(std::move(draft));
	const auto applied = widget->applyDraftForRegressionTest();
	widget->focusFieldForRegressionTest();
	const auto draftReady = WaitForRegressionCondition(
		[&] {
			return widget->fieldFocusedForRegressionTest()
				   && widget->emojiSuggestionsCreatedForRegressionTest()
				   && widget->draftTextForRegressionTest() == u":smil"_q;
		},
		5000);
	QCoreApplication::processEvents();
	const auto draftShown = widget->emojiSuggestionsShownForRegressionTest();
	const auto draftSelected
		= widget->emojiSuggestionsHaveSelectionForRegressionTest();
	const auto draftScans
		= widget->emojiSuggestionsCustomScansForRegressionTest();
	const auto draftConsumed
		= widget->emojiSuggestionsConsumeReturnForRegressionTest();
	const auto draftPreserved
		= widget->draftTextForRegressionTest() == u":smil"_q;

	reset();
	widget->focusFieldForRegressionTest();
	widget->initFieldAutocompleteForRegressionTest();
	QCoreApplication::processEvents();
	const auto pasteStartedEmpty
		= widget->fieldFocusedForRegressionTest()
		  && !widget->emojiSuggestionsCreatedForRegressionTest();
	clipboard->setText(u":smil"_q);
	widget->fieldForRegressionTest()->rawTextEdit()->paste();
	const auto pasteReady = WaitForRegressionCondition(
		[&] {
			return widget->emojiSuggestionsCreatedForRegressionTest()
				   && widget->draftTextForRegressionTest() == u":smil"_q;
		},
		5000);
	QCoreApplication::processEvents();
	const auto pasteShown = widget->emojiSuggestionsShownForRegressionTest();
	const auto pasteSelected
		= widget->emojiSuggestionsHaveSelectionForRegressionTest();
	const auto pasteScans
		= widget->emojiSuggestionsCustomScansForRegressionTest();
	const auto pasteConsumed
		= widget->emojiSuggestionsConsumeReturnForRegressionTest();
	const auto pastePreserved
		= widget->draftTextForRegressionTest() == u":smil"_q;
	std::fprintf(stderr,
				 "Emoji edit origins: draft_applied=%d draft_ready=%d "
				 "draft_shown=%d draft_selected=%d "
				 "draft_scans=%d draft_consumed=%d draft_preserved=%d "
				 "paste_empty=%d paste_ready=%d paste_shown=%d "
				 "paste_selected=%d paste_scans=%d "
				 "paste_consumed=%d paste_preserved=%d.\n",
				 applied, draftReady, draftShown, draftSelected, draftScans,
				 draftConsumed, draftPreserved, pasteStartedEmpty, pasteReady,
				 pasteShown, pasteSelected, pasteScans, pasteConsumed,
				 pastePreserved);
	return applied && draftReady && !draftShown && !draftSelected
		   && (draftScans == 0) && !draftConsumed && draftPreserved
		   && pasteStartedEmpty && pasteReady && !pasteShown && !pasteSelected
		   && (pasteScans == 0) && !pasteConsumed && pastePreserved;
}

[[nodiscard]] bool
GroupCallBarDeferredCreationRegressionPasses(not_null<HistoryWidget *> widget,
											 not_null<History *> history,
											 not_null<History *> previous) {
	const auto chat = history->peer->asChat();
	const auto previousChat = previous->peer->asChat();
	if (!chat || !previousChat || widget->history() != history.get()
		|| chat->groupCall() || previousChat->groupCall()) {
		return false;
	}
	const auto cleanup = gsl::finally([&] {
		chat->clearGroupCall();
		previousChat->clearGroupCall();
		QCoreApplication::processEvents();
	});
	const auto deferred = !widget->groupCallBarCreatedForRegressionTest();
	const auto schedule = base::unixtime::now() + 60;
	previousChat->setGroupCall(
		MTP_inputGroupCall(MTP_long(1055001), MTP_long(1)), schedule);
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	const auto previousIgnored
		= !widget->groupCallBarCreatedForRegressionTest();
	previousChat->clearGroupCall();
	chat->setGroupCall(MTP_inputGroupCall(MTP_long(1054001), MTP_long(1)),
					   schedule);
	const auto shown = [&] {
		widget->finishGroupCallBarForRegressionTest();
		return widget->groupCallBarHeightForRegressionTest() > 0;
	};
	const auto shownAfterUpdate = WaitForRegressionCondition(shown, 2000);
	widget->setupGroupCallBarForRegressionTest();
	const auto shownOnSetup = WaitForRegressionCondition(shown, 2000);
	chat->clearGroupCall();
	const auto hiddenAfterUpdate = WaitForRegressionCondition(
		[&] {
			widget->finishGroupCallBarForRegressionTest();
			return widget->groupCallBarCreatedForRegressionTest()
				   && !widget->groupCallBarHeightForRegressionTest();
		},
		2000);
	std::fprintf(
		stderr,
		"Group call bar creation: deferred=%d previous_ignored=%d "
		"shown_after_update=%d shown_on_setup=%d hidden_after_update=%d.\n",
		deferred, previousIgnored, shownAfterUpdate, shownOnSetup,
		hiddenAfterUpdate);
	return deferred && previousIgnored && shownAfterUpdate && shownOnSetup
		   && hiddenAfterUpdate;
}

[[nodiscard]] bool GroupCallBarDeferredButtonRegressionPasses() {
	auto parent = QWidget();
	auto changes = rpl::event_stream<Ui::GroupCallBarContent>();
	auto bar = Ui::GroupCallBar(
		&parent, changes.events_starting_with(Ui::GroupCallBarContent()),
		rpl::single(false));
	bar.resizeToWidth(500);
	Ui::SendPendingMoveResizeEvents(&parent);
	const auto findButton = [](QWidget &root) -> Ui::RoundButton * {
		for (const auto child : root.findChildren<QWidget *>()) {
			if (const auto result = dynamic_cast<Ui::RoundButton *>(child)) {
				return result;
			}
		}
		return nullptr;
	};
	const auto deferred
		= (findButton(parent) == nullptr) && (bar.height() == 0);
	changes.fire_copy(Ui::GroupCallBarContent{
		.scheduleDate = base::unixtime::now() + 60,
		.shown = false,
	});
	const auto deferredScheduled = (findButton(parent) == nullptr);
	auto clicks = 0;
	auto lifetime = rpl::lifetime();
	bar.joinClicks() | rpl::on_next([&] { ++clicks; }, lifetime);
	changes.fire_copy(Ui::GroupCallBarContent{.shown = true});
	Ui::SendPendingMoveResizeEvents(&parent);
	bar.finishAnimating();
	const auto join = findButton(parent);
	const auto joined = (join != nullptr) && (bar.height() > 0);
	if (join) {
		join->clicked(Qt::NoModifier, Qt::LeftButton);
	}
	changes.fire_copy(Ui::GroupCallBarContent{
		.scheduleDate = base::unixtime::now() + 60,
		.shown = true,
	});
	Ui::SendPendingMoveResizeEvents(&parent);
	bar.finishAnimating();
	const auto scheduled = findButton(parent);
	const auto scheduledShown = (scheduled != nullptr) && (bar.height() > 0);
	if (scheduled) {
		scheduled->clicked(Qt::NoModifier, Qt::LeftButton);
	}
	changes.fire_copy(Ui::GroupCallBarContent());
	Ui::SendPendingMoveResizeEvents(&parent);
	bar.finishAnimating();
	const auto hidden = (bar.height() == 0);
	changes.fire_copy(Ui::GroupCallBarContent{.shown = true});
	Ui::SendPendingMoveResizeEvents(&parent);
	bar.finishAnimating();
	const auto reopened = findButton(parent);
	if (reopened) {
		reopened->clicked(Qt::NoModifier, Qt::LeftButton);
	}
	auto initiallyShownParent = QWidget();
	auto initiallyShownChanges = rpl::event_stream<Ui::GroupCallBarContent>();
	auto initiallyShown
		= Ui::GroupCallBar(&initiallyShownParent,
						   initiallyShownChanges.events_starting_with(
							   Ui::GroupCallBarContent{.shown = true}),
						   rpl::single(false));
	initiallyShown.resizeToWidth(500);
	Ui::SendPendingMoveResizeEvents(&initiallyShownParent);
	initiallyShown.finishAnimating();
	const auto passed
		= deferred && deferredScheduled && joined && scheduledShown && hidden
		  && reopened && (bar.height() > 0) && (clicks == 3)
		  && findButton(initiallyShownParent) && (initiallyShown.height() > 0);
	if (!passed) {
		std::fprintf(stderr,
					 "Group call bar fixture: deferred=%d "
					 "scheduled_deferred=%d joined=%d scheduled=%d hidden=%d "
					 "reopened=%d height=%d clicks=%d initially_shown=%d "
					 "initial_height=%d.\n",
					 deferred, deferredScheduled, joined, scheduledShown,
					 hidden, bool(reopened), bar.height(), clicks,
					 bool(findButton(initiallyShownParent)),
					 initiallyShown.height());
	}
	return passed;
}

[[maybe_unused, nodiscard]] CacheChatSwitchRegressionResult
RunCacheChatSwitchLatencyRegression(not_null<Main::Account *> account,
									Window::Controller *window,
									MainThreadWorkBudgetRun &timingBudgetRun) {
	auto result = CacheChatSwitchRegressionResult();
	const auto controller = window ? window->sessionController() : nullptr;
	if (!controller || (&controller->session() != &account->session())) {
		return result;
	}
	auto &session = account->session();
	auto &data = session.data();
	const auto makeHistory = [&](ChatId id) {
		const auto chat = data.chat(id);
		const auto peer = not_null<PeerData *>(static_cast<PeerData *>(&*chat));
		session.api().processFullPeer(
			peer, RegressionChatFullReply(id, 1, u"+10000000001"_q, UserId(1)));
		return data.history(peer);
	};
	const auto firstHistory = makeHistory(ChatId(1051));
	const auto secondHistory = makeHistory(ChatId(1052));
	const auto emptyFirstHistory = makeHistory(ChatId(1'050'051));
	const auto emptySecondHistory = makeHistory(ChatId(1'050'052));
	const auto makeUiHistory = [&](ChatId id, int messageId) {
		data.processChats(MTP_vector<MTPChat>({MTP_chat(
			MTP_flags(MTPDchat::Flags()), MTP_long(id.bare),
			MTP_string(u"Chat layout regression"_q), MTP_chatPhotoEmpty(),
			MTP_int(3), MTP_int(1), MTP_int(1), MTPInputChannel(),
			MTPChatAdminRights(), MTPChatBannedRights())}));
		const auto history = makeHistory(id);
		history->getReadyFor(ShowAtTheEndMsgId);
		history->addOlderSlice(QVector<MTPMessage>({RegressionPlainTextMessage(
			messageId, session.userPeerId(), peerFromChat(id), u"layout"_q)}));
		history->markLoadedAtTop();
		return history;
	};
	const auto firstUiHistory = makeUiHistory(ChatId(1054), 10'540'001);
	const auto secondUiHistory = makeUiHistory(ChatId(1055), 10'550'001);
	result.dialogHistoriesReady
		= !firstHistory->isEmpty() && !secondHistory->isEmpty()
		  && HasExpectedParticipants(data.chat(ChatId(1051)), UserId(1))
		  && HasExpectedParticipants(data.chat(ChatId(1052)), UserId(1))
		  && !firstUiHistory->isEmpty() && !secondUiHistory->isEmpty()
		  && firstUiHistory->loadedAtTop() && firstUiHistory->loadedAtBottom()
		  && secondUiHistory->loadedAtTop() && secondUiHistory->loadedAtBottom()
		  && HasExpectedParticipants(data.chat(ChatId(1054)), UserId(1))
		  && HasExpectedParticipants(data.chat(ChatId(1055)), UserId(1))
		  && (firstHistory->unreadCount() == 7)
		  && (secondHistory->unreadCount() == 6)
		  && firstHistory->isReadyFor(ShowAtUnreadMsgId)
		  && secondHistory->isReadyFor(ShowAtUnreadMsgId);
	result.syntheticHistoriesReady
		= emptyFirstHistory->isEmpty() && emptySecondHistory->isEmpty()
		  && emptyFirstHistory->isReadyFor(ShowAtUnreadMsgId)
		  && emptySecondHistory->isReadyFor(ShowAtUnreadMsgId);
	const auto historyWidget
		= controller->content()->historyWidgetForRegressionTest();
	if (!historyWidget) {
		return result;
	}
	auto &regressionSettings = Core::App().settings();
	const auto originalTabbedSelectorSectionEnabled
		= regressionSettings.tabbedSelectorSectionEnabled();
	const auto originalThirdSectionInfoEnabled
		= regressionSettings.thirdSectionInfoEnabled();
	regressionSettings.setTabbedSelectorSectionEnabled(false);
	regressionSettings.setThirdSectionInfoEnabled(false);
	controller->updateColumnLayout();
	QCoreApplication::processEvents();
	historyWidget->clearFieldFocusForRegressionTest();
	historyWidget->setDraftTextForRegressionTest(QString());
	historyWidget->hideFieldAutocompleteForRegressionTest();
	historyWidget->resetFieldAutocompleteForRegressionTest();
	const auto settleHistoryUnfocused = [&] {
		const auto settled = WaitForRegressionCondition(
			[&] {
				return historyWidget
					->historyTransitionFinishedForRegressionTest();
			},
			1500);
		result.chatSwitchTransitionsSettled
			= result.chatSwitchTransitionsSettled && settled;
		QCoreApplication::processEvents();
		historyWidget->clearFieldFocusForRegressionTest();
		QCoreApplication::processEvents();
		historyWidget->clearFieldFocusForRegressionTest();
		return settled;
	};
	auto chatSwitchWindows = std::vector<MainThreadWorkInterval>();
	auto chatSwitchCpuClockAvailable = true;
	auto chatSwitchProcessCpuClockAvailable = true;
	auto chatSwitchIndex = 0;
	const auto showPeerHistoryMeasured = [&](auto history) {
		const auto index = chatSwitchIndex++;
		if ((index == 0) && !result.initialHistoryWindowActivated) {
			controller->showPeerHistory(history);
			return qint64(-1);
		}
		if ((index > 0) && result.chatSwitchWindowsActivated
			&& !IsWindowActiveForRegression(Core::App(), window, false)) {
			const auto activation
				= ActivateWindowForRegression(Core::App(), window, false);
			if (activation != WindowActivationForRegressionResult::Activated
				|| !IsWindowActiveForRegression(Core::App(), window, false)) {
				result.chatSwitchWindowsActivated = false;
				controller->showPeerHistory(history);
				return qint64(-1);
			}
		}
		if ((index > 0) && !result.chatSwitchWindowsActivated) {
			controller->showPeerHistory(history);
			return qint64(-1);
		}
		const auto peerId = qint64(history->peer->id.value);
		const auto startedAt = QDateTime::currentDateTime();
		const auto mainThreadBefore = MainThreadCpuTimeNanoseconds();
		const auto processBefore = ProcessCpuTimeNanoseconds();
		auto timer = QElapsedTimer();
		timer.start();
		const auto startedAtSteadyNanoseconds
			= std::chrono::duration_cast<std::chrono::nanoseconds>(
				  std::chrono::steady_clock::now().time_since_epoch())
				  .count();
		controller->showPeerHistory(history);
		const auto wallDurationNanoseconds = timer.nsecsElapsed();
		const auto mainThreadAfter = MainThreadCpuTimeNanoseconds();
		const auto processAfter = ProcessCpuTimeNanoseconds();
		const auto mainThreadWorkNanoseconds
			= (mainThreadBefore && mainThreadAfter)
				  ? std::max(qint64(0), *mainThreadAfter - *mainThreadBefore)
				  : qint64(-1);
		const auto processWorkNanoseconds
			= (processBefore && processAfter)
				  ? std::max(qint64(0), *processAfter - *processBefore)
				  : qint64(-1);
		chatSwitchCpuClockAvailable
			= chatSwitchCpuClockAvailable && (mainThreadWorkNanoseconds >= 0);
		chatSwitchProcessCpuClockAvailable = chatSwitchProcessCpuClockAvailable
											 && (processWorkNanoseconds >= 0);
		if ((index > 0)
			&& (mainThreadWorkNanoseconds
				> result.maxChatSwitchMainThreadWorkNanoseconds)) {
			result.maxChatSwitchMainThreadWorkNanoseconds
				= mainThreadWorkNanoseconds;
			result.maxChatSwitchIndex = index;
			result.maxChatSwitchPeerId = peerId;
		}
		if (index == 0) {
			result.initialHistorySelectionNanoseconds = wallDurationNanoseconds;
			result.initialHistorySelectionMainThreadWorkNanoseconds
				= mainThreadWorkNanoseconds;
			result.initialHistorySelectionPeerId = peerId;
		} else {
			result.maxRecurringChatSwitchMainThreadWorkNanoseconds = std::max(
				result.maxRecurringChatSwitchMainThreadWorkNanoseconds,
				mainThreadWorkNanoseconds);
		}
		if (index > 0) {
			result.maxChatSwitchNanoseconds = std::max(
				result.maxChatSwitchNanoseconds, wallDurationNanoseconds);
		}
		const auto label
			= (index == 0)
				  ? u"initial history selection index=%1 peer_id=%2"_q
						.arg(index)
						.arg(peerId)
				  : u"chat switch index=%1 peer_id=%2"_q.arg(index).arg(peerId);
		const auto interval = MainThreadWorkInterval{
			startedAt,
			wallDurationNanoseconds,
			mainThreadWorkNanoseconds,
			processWorkNanoseconds,
			label,
			startedAtSteadyNanoseconds,
			mainThreadAfter.value_or(-1),
		};
		chatSwitchWindows.push_back(interval);
		return wallDurationNanoseconds;
	};
	// A separate test window has just been created. Let its initial layout and
	// queued UI updates settle before timing its first history selection.
	// A real first selection runs in the foreground app, so wait for this
	// fixture window's activation before starting the cold measurement.
	settleHistoryUnfocused();
	Platform::ActivateThisProcess(window->widget());
	result.initialHistoryWindowActivated
		= (ActivateWindowForRegression(Core::App(), window, false)
		   == WindowActivationForRegressionResult::Activated);
	// Activation can enqueue native focus and layout events after the
	// initial hidden-window settle. Drain those before the cold first
	// history selection so its measurement covers showing history, not
	// finishing window activation.
	settleHistoryUnfocused();
	result.initialHistoryWindowActivated
		= result.initialHistoryWindowActivated
		  && IsWindowActiveForRegression(Core::App(), window, false);
	showPeerHistoryMeasured(emptyFirstHistory);
	settleHistoryUnfocused();
	constexpr auto kWarmupChatSwitches = 8;
	for (auto i = 0; i != kWarmupChatSwitches; ++i) {
		const auto target = (i % 2) ? firstHistory : secondHistory;
		showPeerHistoryMeasured(target);
		settleHistoryUnfocused();
	}
	for (const auto &target : {emptyFirstHistory, emptySecondHistory}) {
		showPeerHistoryMeasured(target);
		settleHistoryUnfocused();
	}
	showPeerHistoryMeasured(firstUiHistory);
	settleHistoryUnfocused();
	showPeerHistoryMeasured(secondUiHistory);
	historyWidget->clearFieldFocusForRegressionTest();
	historyWidget->setDraftTextForRegressionTest(QString());
	historyWidget->hideFieldAutocompleteForRegressionTest();
	historyWidget->resetFieldAutocompleteForRegressionTest();
	historyWidget->initFieldAutocompleteForRegressionTest();
	const auto autocompleteBuildsBeforeFocus
		= historyWidget->fieldAutocompleteBuildCountForRegressionTest();
	const auto autocompleteDeferredUntilFocus
		= (autocompleteBuildsBeforeFocus == 0)
		  && (historyWidget->fieldAutocompletePeerForRegressionTest()
			  == nullptr)
		  && !historyWidget->fieldFocusedForRegressionTest();
	const auto secondHistoryTransitionSettled = WaitForRegressionCondition(
		[&] {
			return historyWidget->historyTransitionFinishedForRegressionTest();
		},
		1500);
	result.chatSwitchTransitionsSettled
		= result.chatSwitchTransitionsSettled && secondHistoryTransitionSettled;
	historyWidget->clearFieldFocusForRegressionTest();
	historyWidget->focusFieldForRegressionTest();
	const auto autocompleteBuiltOnFocus = WaitForRegressionCondition(
		[&] {
			return (historyWidget
						->fieldAutocompleteBuildCountForRegressionTest()
					== 1)
				   && (historyWidget->fieldAutocompletePeerForRegressionTest()
					   == secondUiHistory->peer.get())
				   && historyWidget->fieldFocusedForRegressionTest();
		},
		1000);
	const auto autocompleteBuildsAfterFocus
		= historyWidget->fieldAutocompleteBuildCountForRegressionTest();
	const auto autocompletePeerMatchesAfterFocus
		= (historyWidget->fieldAutocompletePeerForRegressionTest()
		   == secondUiHistory->peer.get());
	const auto autocompleteFocusedAfterFocus
		= historyWidget->fieldFocusedForRegressionTest();
	QCoreApplication::processEvents();
	const auto emojiSuggestionsDeferred
		= historyWidget->fieldFocusedForRegressionTest()
		  && !historyWidget->emojiSuggestionsCreatedForRegressionTest();
	const auto savedSuggestEmoji = Core::App().settings().suggestEmoji();
	Core::App().settings().setSuggestEmoji(true);
	const auto rawField
		= historyWidget->fieldForRegressionTest()->rawTextEdit();
	for (const auto character : u":smil"_q) {
		auto key = QKeyEvent(QEvent::KeyPress, character.toUpper().unicode(),
							 Qt::NoModifier, QString(character));
		QCoreApplication::sendEvent(rawField.get(), &key);
		auto release
			= QKeyEvent(QEvent::KeyRelease, character.toUpper().unicode(),
						Qt::NoModifier, QString(character));
		QCoreApplication::sendEvent(rawField.get(), &release);
		QCoreApplication::processEvents();
	}
	const auto typedTextPreserved
		= (historyWidget->draftTextForRegressionTest() == u":smil"_q);
	const auto emojiSuggestionsShown = WaitForRegressionCondition(
		[&] {
			return historyWidget->emojiSuggestionsShownForRegressionTest()
				   && historyWidget
						  ->emojiSuggestionsHaveSelectionForRegressionTest();
		},
		5000);
	historyWidget->setDraftTextForRegressionTest(QString());
	Core::App().settings().setSuggestEmoji(savedSuggestEmoji);
	std::fprintf(
		stderr, "Emoji suggestions fixture: deferred=%d typed=%d shown=%d.\n",
		emojiSuggestionsDeferred, typedTextPreserved, emojiSuggestionsShown);
	std::fprintf(
		stderr,
		"Focused autocomplete fixture: built_on_focus=%d peer_matches=%d "
		"history_matches=%d participants=%d.\n",
		autocompleteBuiltOnFocus, autocompletePeerMatchesAfterFocus,
		historyWidget->history() == secondUiHistory.get(),
		HasExpectedParticipants(data.chat(ChatId(1055)), UserId(1)));
	historyWidget->setDraftTextForRegressionTest(u"@"_q);
	result.fieldAutocompleteSuggestionsReady = WaitForRegressionCondition(
		[&] {
			return historyWidget
				->fieldAutocompleteSuggestionsReadyForRegressionTest();
		},
		1000);
	historyWidget->setDraftTextForRegressionTest(QString());
	historyWidget->hideFieldAutocompleteForRegressionTest();
	historyWidget->returnTabbedSelector();
	const auto tabbedPanelBuildsAfterReturn
		= historyWidget->tabbedPanelBuildCountForRegressionTest();
	historyWidget->returnTabbedSelector();
	const auto repeatedSelectorReturnReused
		= (historyWidget->tabbedPanelBuildCountForRegressionTest()
		   == tabbedPanelBuildsAfterReturn);
	const auto tabbedPanelBuildsBeforeSwitch
		= historyWidget->tabbedPanelBuildCountForRegressionTest();
	showPeerHistoryMeasured(firstUiHistory);
	settleHistoryUnfocused();
	const auto autocompleteRestoredAfterSwitch = WaitForRegressionCondition(
		[&] {
			return historyWidget->fieldAutocompletePeerForRegressionTest()
				   == firstUiHistory->peer.get();
		},
		1000);
	const auto autocompleteBuildsAfterSwitch
		= historyWidget->fieldAutocompleteBuildCountForRegressionTest();
	const auto autocompletePeerMatches
		= (historyWidget->fieldAutocompletePeerForRegressionTest()
		   == firstUiHistory->peer.get());
	std::fprintf(stderr,
				 "Autocomplete switch fixture: history_matches=%d "
				 "peer_matches=%d.\n",
				 historyWidget->history() == firstUiHistory.get(),
				 autocompletePeerMatches);
	const auto tabbedPanelBuildsAfterSwitch
		= historyWidget->tabbedPanelBuildCountForRegressionTest();
	result.chatSwitchComposeUiReused
		= repeatedSelectorReturnReused && autocompleteDeferredUntilFocus
		  && autocompleteBuiltOnFocus && (autocompleteBuildsAfterFocus == 1)
		  && emojiSuggestionsDeferred && typedTextPreserved
		  && emojiSuggestionsShown && autocompletePeerMatchesAfterFocus
		  && autocompleteFocusedAfterFocus
		  && (autocompleteBuildsAfterSwitch == autocompleteBuildsAfterFocus)
		  && (tabbedPanelBuildsAfterSwitch == tabbedPanelBuildsBeforeSwitch)
		  && autocompleteRestoredAfterSwitch && autocompletePeerMatches
		  && result.chatSwitchTransitionsSettled;
	std::fprintf(
		stderr,
		"Chat switch compose UI reuse: autocomplete_builds_before_focus=%d "
		"autocomplete_deferred_until_focus=%d "
		"autocomplete_builds_after_focus=%d "
		"autocomplete_builds_after=%d autocomplete_peer_matches=%d "
		"autocomplete_focused_after_focus=%d "
		"tabbed_panel_builds_before=%d tabbed_panel_builds_after=%d "
		"repeated_selector_return_reused=%d "
		"transitions_settled=%d.\n",
		autocompleteBuildsBeforeFocus, autocompleteDeferredUntilFocus,
		autocompleteBuildsAfterFocus, autocompleteBuildsAfterSwitch,
		autocompletePeerMatches, autocompleteFocusedAfterFocus,
		tabbedPanelBuildsBeforeSwitch, tabbedPanelBuildsAfterSwitch,
		repeatedSelectorReturnReused, result.chatSwitchTransitionsSettled);
	const auto emojiEditOriginsPreserved
		= EmojiSuggestionsEditOriginRegressionPasses(historyWidget,
													 firstUiHistory);
	result.chatSwitchComposeUiReused
		= result.chatSwitchComposeUiReused && emojiEditOriginsPreserved;
	const auto groupCallBarCreationPassed
		= GroupCallBarDeferredCreationRegressionPasses(
			historyWidget, firstUiHistory, secondUiHistory);
	const auto commandBotId = UserId(1081);
	const auto commandBot = data.processUsers(MTP_vector<MTPUser>({
		RegressionBotUser(commandBotId),
	}));
	auto startedBotHistory = false;
	auto menuButtonVisible = false;
	auto menuAutocompleteWasDeferred = false;
	auto menuClickedUnfocused = false;
	auto menuCommandsShown = false;
	auto commandStartVisible = false;
	auto commandAutocompleteWasDeferred = false;
	auto startClickedUnfocused = false;
	auto startCommandsShown = false;
	if (commandBot && commandBot->botInfo) {
		commandBot->botInfo->commands.push_back({
			.command = u"help"_q,
			.description = u"Show help"_q,
		});
		emptyFirstHistory->peer->asChat()->participants.emplace(commandBot);
		emptyFirstHistory->peer->asChat()->setBotCommands({
			{commandBotId, commandBot->botInfo->commands},
		});
		const auto commandBotHistory = data.history(commandBot);
		commandBotHistory->getReadyFor(ShowAtTheEndMsgId);
		commandBotHistory->addOlderSlice(QVector<MTPMessage>({
			RegressionPlainTextMessage(10'810'001, session.userPeerId(),
									   peerFromUser(commandBotId), u"/start"_q),
		}));
		startedBotHistory = !commandBotHistory->isEmpty()
							&& (commandBotHistory->lastMessage() != nullptr)
							&& commandBotHistory->isReadyFor(ShowAtTheEndMsgId);
		if (startedBotHistory) {
			showPeerHistoryMeasured(commandBotHistory);
			settleHistoryUnfocused();
			historyWidget->resetFieldAutocompleteForRegressionTest();
			menuAutocompleteWasDeferred
				= (historyWidget->fieldAutocompletePeerForRegressionTest()
				   == nullptr)
				  && !historyWidget->fieldFocusedForRegressionTest()
				  && (historyWidget
						  ->fieldAutocompleteBuildCountForRegressionTest()
					  == 0);
			menuButtonVisible = WaitForRegressionCondition(
				[&] {
					return historyWidget
						->botMenuButtonVisibleForRegressionTest();
				},
				1000);
			menuClickedUnfocused
				= menuButtonVisible
				  && historyWidget->clickBotMenuForRegressionTest();
			menuCommandsShown
				= menuClickedUnfocused
				  && WaitForRegressionCondition(
					  [&] {
						  return historyWidget
							  ->fieldAutocompleteSuggestionsReadyForRegressionTest();
					  },
					  1000);
			result.menuCommandsShownWhileFieldUnfocused = menuCommandsShown;
			historyWidget->hideFieldAutocompleteForRegressionTest();
			historyWidget->setDraftTextForRegressionTest(QString());
			auto revealProbeItem = commandBotHistory->lastMessage();
			const auto revealProbeReady = WaitForRegressionCondition(
				[&] { return revealProbeItem && revealProbeItem->mainView(); },
				1000);
			const auto revealProbeHasView
				= revealProbeReady && revealProbeItem->mainView();
			if (revealProbeHasView) {
				result.pendingRevealStartedAfterControlsGeometry
					= historyWidget
						  ->updateControlsGeometryStartsPendingRevealForRegressionTest(
							  revealProbeItem);
			}
			std::fprintf(stderr,
						 "Pending reveal controls geometry: "
						 "target_available=%d "
						 "started=%d.\n",
						 revealProbeHasView,
						 result.pendingRevealStartedAfterControlsGeometry);
			showPeerHistoryMeasured(emptyFirstHistory);
			settleHistoryUnfocused();
			historyWidget->resetFieldAutocompleteForRegressionTest();
			commandAutocompleteWasDeferred
				= (historyWidget->fieldAutocompletePeerForRegressionTest()
				   == nullptr)
				  && !historyWidget->fieldFocusedForRegressionTest()
				  && (historyWidget
						  ->fieldAutocompleteBuildCountForRegressionTest()
					  == 0);
			commandStartVisible = WaitForRegressionCondition(
				[&] {
					return historyWidget
						->botCommandStartVisibleForRegressionTest();
				},
				1000);
			startClickedUnfocused
				= commandStartVisible
				  && historyWidget->clickBotCommandStartForRegressionTest();
			startCommandsShown
				= startClickedUnfocused
				  && WaitForRegressionCondition(
					  [&] {
						  return historyWidget
							  ->fieldAutocompleteSuggestionsReadyForRegressionTest();
					  },
					  1000);
			result.botCommandsShownWhileFieldUnfocused
				= menuAutocompleteWasDeferred
				  && result.menuCommandsShownWhileFieldUnfocused
				  && commandAutocompleteWasDeferred && startCommandsShown;
			historyWidget->hideFieldAutocompleteForRegressionTest();
			historyWidget->setDraftTextForRegressionTest(QString());
		}
	}
	std::fprintf(
		stderr,
		"Bot command controls while field unfocused: started_history=%d "
		"menu_button_visible=%d menu_autocomplete_deferred=%d "
		"menu_clicked=%d menu_suggestions_shown=%d "
		"start_button_visible=%d start_autocomplete_deferred=%d "
		"start_clicked=%d start_suggestions_shown=%d.\n",
		startedBotHistory, menuButtonVisible, menuAutocompleteWasDeferred,
		menuClickedUnfocused, menuCommandsShown, commandStartVisible,
		commandAutocompleteWasDeferred, startClickedUnfocused,
		startCommandsShown);
	auto slowAttachMenuCallbacks = std::vector<MainThreadWorkInterval>();
	auto attachMenuCallbacks = std::vector<MainThreadWorkInterval>();
	const auto collectSlowAttachMenuCallbacks = [&](const QString &label) {
		for (const auto &measurement :
			 historyWidget
				 ->attachMenuBuildCallbackMeasurementsForRegressionTest()) {
			const auto interval = MainThreadWorkInterval{
				measurement.startedAt,
				measurement.wallNanoseconds,
				measurement.mainThreadCpuNanoseconds,
				measurement.processCpuNanoseconds,
				label,
				measurement.startedAtSteadyNanoseconds,
			};
			attachMenuCallbacks.push_back(interval);
			if (measurement.wallNanoseconds >= kMaxChatSwitchNanoseconds) {
				slowAttachMenuCallbacks.push_back(interval);
			}
		}
	};
	const auto attachPeerId = UserId(1053);
	data.processUsers(MTP_vector<MTPUser>({
		RegressionUser(attachPeerId, false, u"1053"_q),
	}));
	const auto attachPeer = data.user(attachPeerId);
	session.attachWebView().setAttachBotsForRegressionTest({});
	const auto attachHistory = data.history(attachPeer);
	showPeerHistoryMeasured(attachHistory);
	QCoreApplication::processEvents();
	const auto buildsBeforePrime
		= historyWidget->attachMenuBuildCountForRegressionTest();
	constexpr auto kAttachMenuRegressionBotCount = 20;
	result.attachMenuBotCount = kAttachMenuRegressionBotCount;
	auto attachBotUsers = QVector<MTPUser>();
	attachBotUsers.reserve(kAttachMenuRegressionBotCount);
	auto attachBots = std::vector<InlineBots::AttachWebViewBot>();
	attachBots.reserve(kAttachMenuRegressionBotCount);
	for (auto i = 0; i != kAttachMenuRegressionBotCount; ++i) {
		const auto botId = UserId(1054 + i);
		attachBotUsers.push_back(RegressionBotUser(botId));
	}
	data.processUsers(MTP_vector<MTPUser>(std::move(attachBotUsers)));
	for (auto i = 0; i != kAttachMenuRegressionBotCount; ++i) {
		const auto botId = UserId(1054 + i);
		attachBots.push_back(InlineBots::AttachWebViewBot{
			.user = data.user(botId),
			.name = u"Regression attach bot %1"_q.arg(i),
			.types = InlineBots::PeerTypes(InlineBots::PeerType::User),
			.inAttachMenu = true,
		});
	}
	const auto lastAttachBotId
		= UserId(1054 + kAttachMenuRegressionBotCount - 1);
	session.attachWebView().setAttachBotsForRegressionTest(
		std::move(attachBots));
	QCoreApplication::processEvents();
	result.attachMenuBuildDeferredUntilHover
		= (historyWidget->attachMenuBuildCountForRegressionTest()
		   == buildsBeforePrime);
	historyWidget->resetAttachMenuBuildCallbackMeasurementsForRegressionTest();
	auto primeTimer = QElapsedTimer();
	primeTimer.start();
	auto primeEnter = QEvent(QEvent::Enter);
	QCoreApplication::sendEvent(historyWidget->attachToggleForRegressionTest(),
								&primeEnter);
	const auto attachBotAppeared = WaitForRegressionCondition(
		[&] {
			return historyWidget->attachMenuContainsBotForRegressionTest(
				lastAttachBotId);
		},
		1000);
	result.attachMenuFirstHoverNanoseconds = primeTimer.nsecsElapsed();
	result.attachMenuFirstHoverCallbackCpuNanoseconds
		= historyWidget
			  ->attachMenuBuildMaxCallbackCpuNanosecondsForRegressionTest();
	result.attachMenuFirstHoverCallbackWallNanoseconds
		= historyWidget
			  ->attachMenuBuildMaxCallbackWallNanosecondsForRegressionTest();
	collectSlowAttachMenuCallbacks(u"first hover callback"_q);
	const auto attachMenuPrimed
		= historyWidget->attachMenuExistsForRegressionTest()
		  && (historyWidget->attachMenuBuildCountForRegressionTest()
			  == buildsBeforePrime + 1)
		  && attachBotAppeared && result.attachMenuBuildDeferredUntilHover;
	showPeerHistoryMeasured(firstHistory);
	QCoreApplication::processEvents();
	showPeerHistoryMeasured(attachHistory);
	QCoreApplication::processEvents();
	const auto buildsBeforeCachedHover
		= historyWidget->attachMenuBuildCountForRegressionTest();
	const auto attachMenuHoverStartedAtTimestamp = QDateTime::currentDateTime();
	const auto attachMenuHoverStartedAt
		= ThreadCpuTimeNanosecondsForRegressionTest();
	const auto attachMenuHoverProcessStartedAt = ProcessCpuTimeNanoseconds();
	auto attachMenuHoverTimer = QElapsedTimer();
	attachMenuHoverTimer.start();
	const auto attachMenuHoverStartedAtSteadyNanoseconds
		= std::chrono::duration_cast<std::chrono::nanoseconds>(
			  std::chrono::steady_clock::now().time_since_epoch())
			  .count();
	auto cachedEnter = QEvent(QEvent::Enter);
	QCoreApplication::sendEvent(historyWidget->attachToggleForRegressionTest(),
								&cachedEnter);
	const auto attachMenuHoverWallNanoseconds
		= attachMenuHoverTimer.nsecsElapsed();
	const auto attachMenuHoverFinishedAt
		= ThreadCpuTimeNanosecondsForRegressionTest();
	const auto attachMenuHoverProcessFinishedAt = ProcessCpuTimeNanoseconds();
	result.attachMenuHoverNanoseconds
		= (attachMenuHoverStartedAt && attachMenuHoverFinishedAt
		   && (*attachMenuHoverFinishedAt >= *attachMenuHoverStartedAt))
			  ? (*attachMenuHoverFinishedAt - *attachMenuHoverStartedAt)
			  : qint64(-1);
	result.attachMenuHoverCallbackWallNanoseconds
		= attachMenuHoverWallNanoseconds;
	const auto attachMenuHoverProcessNanoseconds
		= (attachMenuHoverProcessStartedAt && attachMenuHoverProcessFinishedAt
		   && (*attachMenuHoverProcessFinishedAt
			   >= *attachMenuHoverProcessStartedAt))
			  ? (*attachMenuHoverProcessFinishedAt
				 - *attachMenuHoverProcessStartedAt)
			  : qint64(-1);
	const auto attachMenuHoverInterval = MainThreadWorkInterval{
		attachMenuHoverStartedAtTimestamp,
		attachMenuHoverWallNanoseconds,
		result.attachMenuHoverNanoseconds,
		attachMenuHoverProcessNanoseconds,
		u"cached hover callback"_q,
		attachMenuHoverStartedAtSteadyNanoseconds,
	};
	attachMenuCallbacks.push_back(attachMenuHoverInterval);
	if (attachMenuHoverWallNanoseconds >= kMaxChatSwitchNanoseconds) {
		slowAttachMenuCallbacks.push_back(attachMenuHoverInterval);
	}
	result.attachMenuCacheReused
		= attachMenuPrimed && historyWidget->attachMenuExistsForRegressionTest()
		  && (historyWidget->attachMenuBuildCountForRegressionTest()
			  == buildsBeforeCachedHover);
	const auto replacementBotId = UserId(1080);
	data.processUsers(MTP_vector<MTPUser>({
		RegressionBotUser(replacementBotId),
	}));
	const auto replacementBot = data.user(replacementBotId);
	const auto buildsBeforeInvalidation
		= historyWidget->attachMenuBuildCountForRegressionTest();
	historyWidget->resetAttachMenuBuildCallbackMeasurementsForRegressionTest();
	session.attachWebView().setAttachBotsForRegressionTest({
		InlineBots::AttachWebViewBot{
			.user = replacementBot,
			.name = u"Replacement attach bot"_q,
			.types = InlineBots::PeerTypes(InlineBots::PeerType::User),
			.inAttachMenu = true,
		},
	});
	auto invalidationTimer = QElapsedTimer();
	invalidationTimer.start();
	auto invalidatedEnter = QEvent(QEvent::Enter);
	QCoreApplication::sendEvent(historyWidget->attachToggleForRegressionTest(),
								&invalidatedEnter);
	const auto replacementBotAppeared = WaitForRegressionCondition(
		[&] {
			return historyWidget->attachMenuContainsBotForRegressionTest(
				replacementBotId);
		},
		1000);
	result.attachMenuInvalidationHoverNanoseconds
		= invalidationTimer.nsecsElapsed();
	result.attachMenuInvalidationCallbackCpuNanoseconds
		= historyWidget
			  ->attachMenuBuildMaxCallbackCpuNanosecondsForRegressionTest();
	result.attachMenuInvalidationCallbackWallNanoseconds
		= historyWidget
			  ->attachMenuBuildMaxCallbackWallNanosecondsForRegressionTest();
	collectSlowAttachMenuCallbacks(u"invalidation hover callback"_q);
	result.attachMenuInvalidationRebuilt
		= replacementBotAppeared
		  && (historyWidget->attachMenuBuildCountForRegressionTest()
			  == buildsBeforeInvalidation + 1);
	const auto premiumBeforeToggle = session.premium();
	const auto buildsBeforePremiumToggle
		= historyWidget->attachMenuBuildCountForRegressionTest();
	const auto premiumToggleApplied = SetRegressionSessionPremium(
		&session, session.userId(), !premiumBeforeToggle);
	const auto premiumMenuInvalidated
		= premiumToggleApplied
		  && !historyWidget->attachMenuExistsForRegressionTest()
		  && (historyWidget->attachMenuBuildCountForRegressionTest()
			  == buildsBeforePremiumToggle);
	historyWidget->resetAttachMenuBuildCallbackMeasurementsForRegressionTest();
	auto premiumEnter = QEvent(QEvent::Enter);
	QCoreApplication::sendEvent(historyWidget->attachToggleForRegressionTest(),
								&premiumEnter);
	const auto premiumMenuAppeared = WaitForRegressionCondition(
		[&] {
			return historyWidget->attachMenuContainsBotForRegressionTest(
				replacementBotId);
		},
		1000);
	const auto premiumBuildCallbackCpuNanoseconds
		= historyWidget
			  ->attachMenuBuildMaxCallbackCpuNanosecondsForRegressionTest();
	if ((result.attachMenuInvalidationCallbackCpuNanoseconds < 0)
		|| (premiumBuildCallbackCpuNanoseconds < 0)) {
		result.attachMenuInvalidationCallbackCpuNanoseconds = -1;
	} else {
		result.attachMenuInvalidationCallbackCpuNanoseconds
			= std::max(result.attachMenuInvalidationCallbackCpuNanoseconds,
					   premiumBuildCallbackCpuNanoseconds);
	}
	const auto premiumBuildCallbackWallNanoseconds
		= historyWidget
			  ->attachMenuBuildMaxCallbackWallNanosecondsForRegressionTest();
	if ((result.attachMenuInvalidationCallbackWallNanoseconds < 0)
		|| (premiumBuildCallbackWallNanoseconds < 0)) {
		result.attachMenuInvalidationCallbackWallNanoseconds = -1;
	} else {
		result.attachMenuInvalidationCallbackWallNanoseconds
			= std::max(result.attachMenuInvalidationCallbackWallNanoseconds,
					   premiumBuildCallbackWallNanoseconds);
	}
	collectSlowAttachMenuCallbacks(u"invalidation hover callback"_q);
	const auto premiumMenuRebuilt
		= premiumMenuInvalidated && premiumMenuAppeared
		  && (historyWidget->attachMenuBuildCountForRegressionTest()
			  == buildsBeforePremiumToggle + 1);
	const auto premiumRestored = SetRegressionSessionPremium(
		&session, session.userId(), premiumBeforeToggle);
	result.attachMenuInvalidationRebuilt = result.attachMenuInvalidationRebuilt
										   && premiumMenuRebuilt
										   && premiumRestored;
	auto uncachedPeerBots = std::vector<InlineBots::AttachWebViewBot>();
	uncachedPeerBots.reserve(kAttachMenuRegressionBotCount);
	for (auto i = 0; i != kAttachMenuRegressionBotCount; ++i) {
		const auto botId = UserId(1054 + i);
		uncachedPeerBots.push_back(InlineBots::AttachWebViewBot{
			.user = data.user(botId),
			.name = u"Regression attach bot %1"_q.arg(i),
			.types = InlineBots::PeerTypes(InlineBots::PeerType::User),
			.inAttachMenu = true,
		});
	}
	session.attachWebView().setAttachBotsForRegressionTest(
		std::move(uncachedPeerBots));
	result.attachMenuUncachedPeersReady = true;
	result.attachMenuUncachedPeerCallbackCpuNanoseconds = 0;
	result.attachMenuUncachedPeerCallbackWallNanoseconds = 0;
	for (auto i = 0; i != 10; ++i) {
		const auto peerId = UserId(1100 + i);
		data.processUsers(MTP_vector<MTPUser>({
			RegressionUser(peerId, false, QString::number(peerId.bare)),
		}));
		const auto history = data.history(data.user(peerId));
		const auto buildsBeforePeerSwitch
			= historyWidget->attachMenuBuildCountForRegressionTest();
		historyWidget
			->resetAttachMenuBuildCallbackMeasurementsForRegressionTest();
		auto peerTimer = QElapsedTimer();
		peerTimer.start();
		showPeerHistoryMeasured(history);
		QCoreApplication::processEvents();
		const auto buildDeferredUntilEnter
			= (historyWidget->attachMenuBuildCountForRegressionTest()
			   == buildsBeforePeerSwitch);
		auto enter = QEvent(QEvent::Enter);
		QCoreApplication::sendEvent(
			historyWidget->attachToggleForRegressionTest(), &enter);
		const auto lastBotAppeared = WaitForRegressionCondition(
			[&] {
				return historyWidget->attachMenuContainsBotForRegressionTest(
					lastAttachBotId);
			},
			1000);
		result.attachMenuUncachedPeerNanoseconds = std::max(
			result.attachMenuUncachedPeerNanoseconds, peerTimer.nsecsElapsed());
		const auto peerBuildCallbackCpuNanoseconds
			= historyWidget
				  ->attachMenuBuildMaxCallbackCpuNanosecondsForRegressionTest();
		if (peerBuildCallbackCpuNanoseconds < 0) {
			result.attachMenuUncachedPeerCallbackCpuNanoseconds = -1;
		} else if (result.attachMenuUncachedPeerCallbackCpuNanoseconds >= 0) {
			result.attachMenuUncachedPeerCallbackCpuNanoseconds
				= std::max(result.attachMenuUncachedPeerCallbackCpuNanoseconds,
						   peerBuildCallbackCpuNanoseconds);
		}
		const auto peerBuildCallbackWallNanoseconds
			= historyWidget
				  ->attachMenuBuildMaxCallbackWallNanosecondsForRegressionTest();
		if (peerBuildCallbackWallNanoseconds < 0) {
			result.attachMenuUncachedPeerCallbackWallNanoseconds = -1;
		} else if (result.attachMenuUncachedPeerCallbackWallNanoseconds >= 0) {
			result.attachMenuUncachedPeerCallbackWallNanoseconds
				= std::max(result.attachMenuUncachedPeerCallbackWallNanoseconds,
						   peerBuildCallbackWallNanoseconds);
		}
		collectSlowAttachMenuCallbacks(
			u"uncached peer %1 callback"_q.arg(peerId.bare));
		const auto buildCountMatches
			= (historyWidget->attachMenuBuildCountForRegressionTest()
			   == buildsBeforePeerSwitch + 1);
		result.attachMenuUncachedDeferredFailures += !buildDeferredUntilEnter;
		result.attachMenuUncachedMissingBotFailures += !lastBotAppeared;
		result.attachMenuUncachedBuildCountFailures += !buildCountMatches;
		result.attachMenuUncachedPeersReady
			= result.attachMenuUncachedPeersReady && buildDeferredUntilEnter
			  && lastBotAppeared && buildCountMatches;
	}
	result.attachMenuCacheBounded
		= (historyWidget->attachMenuCacheSizeForRegressionTest() <= 8);
	auto &mainWindow = *window->widget();
	mainWindow.activate();
	QCoreApplication::processEvents();
	mainWindow.updateIsActive();
	const auto activeBeforeMinimize = mainWindow.isActive();
	mainWindow.setWindowState(mainWindow.windowState() | Qt::WindowMinimized);
	const auto cachedActiveAfterMinimize = mainWindow.isActive();
	result.minimizedSwitchNanoseconds = showPeerHistoryMeasured(firstHistory);
	result.minimizedRestore
		= activeBeforeMinimize && cachedActiveAfterMinimize
		  && mainWindow.isVisible()
		  && !(mainWindow.windowState() & Qt::WindowMinimized);
	QCoreApplication::processEvents();

	constexpr auto kReactionCount = 73;
	constexpr auto kDocumentsPerReaction = 4;
	constexpr auto kExpectedChatSwitches = kReactionCount;
	auto reactions = QVector<MTPAvailableReaction>();
	reactions.reserve(kReactionCount);
	for (auto i = 0; i != kReactionCount; ++i) {
		reactions.push_back(RegressionAvailableReaction(i));
	}
	auto update = Data::details::IncrementalAvailableReactionsUpdate<
		MTPAvailableReaction, CacheReactionProbe>();
	auto loop = QEventLoop();
	auto completed = false;
	auto timedOut = false;
	auto hydrationCpuClockAvailable = true;
	auto hydrationProcessCpuClockAvailable = true;
	auto slowHydrationCallbacks = std::vector<MainThreadWorkInterval>();
	const auto maybeFinish = [&] {
		if (completed && (result.chatSwitches == kExpectedChatSwitches)) {
			loop.quit();
		}
	};
	auto mediaViews = std::vector<std::shared_ptr<Data::DocumentMedia>>();
	update.start(
		std::move(reactions),
		[&](const MTPAvailableReaction &reaction)
			-> std::optional<CacheReactionProbe> {
			const auto startedAt = QDateTime::currentDateTime();
			const auto startedAtSteadyNanoseconds
				= std::chrono::duration_cast<std::chrono::nanoseconds>(
					  std::chrono::steady_clock::now().time_since_epoch())
					  .count();
			auto hydrationTimer = QElapsedTimer();
			hydrationTimer.start();
			const auto mainThreadBefore = MainThreadCpuTimeNanoseconds();
			const auto processBefore = ProcessCpuTimeNanoseconds();
			const auto documents
				= Data::details::HydrateAvailableReactionDocuments(
					reaction.data(), [&](const MTPDocument &document) {
						++result.hydratedDocuments;
						return data.processDocument(document);
					});
			const auto wallDurationNanoseconds = hydrationTimer.nsecsElapsed();
			const auto mainThreadAfter = MainThreadCpuTimeNanoseconds();
			const auto processAfter = ProcessCpuTimeNanoseconds();
			const auto mainThreadWorkNanoseconds
				= (mainThreadBefore && mainThreadAfter
				   && (*mainThreadAfter >= *mainThreadBefore))
					  ? (*mainThreadAfter - *mainThreadBefore)
					  : qint64(-1);
			const auto processWorkNanoseconds
				= (processBefore && processAfter
				   && (*processAfter >= *processBefore))
					  ? (*processAfter - *processBefore)
					  : qint64(-1);
			hydrationCpuClockAvailable = hydrationCpuClockAvailable
										 && (mainThreadWorkNanoseconds >= 0);
			hydrationProcessCpuClockAvailable
				= hydrationProcessCpuClockAvailable
				  && (processWorkNanoseconds >= 0);
			result.maxHydrationNanoseconds = std::max(
				result.maxHydrationNanoseconds, wallDurationNanoseconds);
			result.maxHydrationMainThreadWorkNanoseconds
				= std::max(result.maxHydrationMainThreadWorkNanoseconds,
						   mainThreadWorkNanoseconds);
			if (wallDurationNanoseconds >= kMaxChatSwitchNanoseconds) {
				slowHydrationCallbacks.push_back({
					startedAt,
					wallDurationNanoseconds,
					mainThreadWorkNanoseconds,
					processWorkNanoseconds,
					u"reaction hydration callback"_q,
					startedAtSteadyNanoseconds,
				});
			}
			if (!documents.centerIcon || !documents.aroundAnimation) {
				return std::nullopt;
			}
			const auto active = !reaction.data().is_inactive();
			const auto parsed = CacheReactionProbe{
            .documents =
                {
                    documents.appearAnimation.get(),
                    documents.selectAnimation.get(),
                    documents.centerIcon->get(),
                    documents.aroundAnimation->get(),
                },
            .active = active,
        };
			++result.reactions;
			QTimer::singleShot(0, &loop, [&] {
				const auto target
					= (result.chatSwitches % 2) ? secondHistory : firstHistory;
				showPeerHistoryMeasured(target);
				result.maxStallNanoseconds
					= std::max(result.maxHydrationNanoseconds,
							   result.maxChatSwitchMainThreadWorkNanoseconds);
				++result.chatSwitches;
				maybeFinish();
			});
			return parsed;
		},
		[&](const auto &reaction) {
			for (const auto document : reaction.documents) {
				mediaViews.push_back(document->createMediaView());
			}
		},
		[] { return false; },
		[&](auto &&, auto &&, crl::time) {
			completed = true;
			maybeFinish();
		});
	QTimer::singleShot(30'000, &loop, [&] {
		timedOut = true;
		loop.quit();
	});
	loop.exec();
	controller->showPeerHistory(firstUiHistory);
	const auto firstUiHistoryLaidOut = WaitForRegressionCondition(
		[&] {
			return (historyWidget->history() == firstUiHistory.get())
				   && historyWidget
						  ->historyTransitionFinishedForRegressionTest()
				   && (firstUiHistory->layoutWidthForRegressionTest() > 0);
		},
		1500);
	const auto originalScale = style::Scale();
	const auto regressionScale = (originalScale < style::kScaleMax)
									 ? (originalScale + 1)
									 : (originalScale - 1);
	const auto originalHistoryLayoutScale
		= firstUiHistory->layoutScaleForRegressionTest();
	const auto originalHistoryFullResizeCount
		= firstUiHistory->layoutFullResizeCountForRegressionTest();
	controller->showPeerHistory(secondUiHistory);
	const auto secondUiHistoryShown = WaitForRegressionCondition(
		[&] {
			return (historyWidget->history() == secondUiHistory.get())
				   && historyWidget
						  ->historyTransitionFinishedForRegressionTest();
		},
		1500);
	style::SetScale(regressionScale);
	controller->showPeerHistory(firstUiHistory);
	const auto firstUiHistoryResized = WaitForRegressionCondition(
		[&] {
			return (historyWidget->history() == firstUiHistory.get())
				   && historyWidget
						  ->historyTransitionFinishedForRegressionTest()
				   && (firstUiHistory->layoutScaleForRegressionTest()
					   == regressionScale)
				   && (firstUiHistory->layoutFullResizeCountForRegressionTest()
					   > originalHistoryFullResizeCount);
		},
		1500);
	result.historyScaleInvalidationRebuilt
		= firstUiHistoryLaidOut && secondUiHistoryShown && firstUiHistoryResized
		  && (originalHistoryLayoutScale != regressionScale);
	style::SetScale(originalScale);
	controller->showPeerHistory(secondUiHistory);
	QCoreApplication::processEvents();
	controller->showPeerHistory(firstUiHistory);
	QCoreApplication::processEvents();
	const auto originalAdaptiveForWide
		= Core::App().settings().adaptiveForWide();
	auto originalChatLayout = Window::Adaptive::ChatLayout::Normal;
	auto originalChatLayoutCaptured = false;
	auto chatLayoutLifetime = rpl::lifetime();
	controller->adaptive().chatLayoutValue() | rpl::take(1)
		| rpl::on_next(
			[&](Window::Adaptive::ChatLayout layout) {
				originalChatLayout = layout;
				originalChatLayoutCaptured = true;
			},
			chatLayoutLifetime);
	QCoreApplication::processEvents();
	if (!originalChatLayoutCaptured) {
		controller->adaptive().setChatLayout(
			Window::Adaptive::ChatLayout::Normal);
		originalChatLayout = Window::Adaptive::ChatLayout::Normal;
		originalChatLayoutCaptured = true;
	}
	if (originalChatLayoutCaptured) {
		controller->showPeerHistory(firstUiHistory);
		const auto firstUiHistoryShown = WaitForRegressionCondition(
			[&] {
				return (historyWidget->history() == firstUiHistory.get())
					   && historyWidget
							  ->historyTransitionFinishedForRegressionTest();
			},
			1500);
		const auto mainWindowWidget = window->widget();
		const auto originalWindowGeometry = mainWindowWidget->normalGeometry();
		const auto originalWindowState = mainWindowWidget->windowState();
		result.historyChatModeWindowWasMaximized
			= mainWindowWidget->isMaximized();
		mainWindowWidget->showNormal();
		QCoreApplication::processEvents();
		Core::App().settings().setAdaptiveForWide(false);
		const auto normalLayoutReached = WaitForRegressionCondition(
			[&] {
				return firstUiHistoryShown
					   && !controller->adaptive().isChatWide()
					   && !firstUiHistory->layoutChatWideForRegressionTest();
			},
			1500);
		for (auto attempt = 0;
			 attempt != 8 && historyWidget->width() < st::adaptiveChatWideWidth;
			 ++attempt) {
			const auto previousWindowWidth = mainWindowWidget->width();
			const auto missingHistoryWidth
				= st::adaptiveChatWideWidth - historyWidget->width();
			mainWindowWidget->resize(previousWindowWidth + missingHistoryWidth
										 + 40,
									 originalWindowGeometry.height());
			QCoreApplication::processEvents();
			if (mainWindowWidget->width() == previousWindowWidth) {
				break;
			}
		}
		if (historyWidget->width() < st::adaptiveChatWideWidth) {
			mainWindowWidget->showMaximized();
			QCoreApplication::processEvents();
		}
		result.historyChatModeWindowWidthForWide = mainWindowWidget->width();
		result.historyChatModeHistoryWidthForWide = historyWidget->width();
		Core::App().settings().setAdaptiveForWide(true);
		const auto wideLayoutReached = WaitForRegressionCondition(
			[&] {
				return (historyWidget->history() == firstUiHistory.get())
					   && (historyWidget->width() >= st::adaptiveChatWideWidth)
					   && controller->adaptive().isChatWide()
					   && firstUiHistory->layoutChatWideForRegressionTest();
			},
			1500);
		const auto layoutWidth = firstUiHistory->layoutWidthForRegressionTest();
		std::fprintf(
			stderr,
			"Wide history fixture: history_matches=%d adaptive_wide=%d "
			"history_wide=%d layout_width=%d loaded_top=%d loaded_bottom=%d "
			"ready_unread=%d.\n",
			historyWidget->history() == firstUiHistory.get(),
			controller->adaptive().isChatWide(),
			firstUiHistory->layoutChatWideForRegressionTest(), layoutWidth,
			firstUiHistory->loadedAtTop(), firstUiHistory->loadedAtBottom(),
			firstUiHistory->isReadyFor(ShowAtUnreadMsgId));
		result.historyChatModeInitiallyWide
			= normalLayoutReached && (layoutWidth > 0) && wideLayoutReached
			  && firstUiHistory->layoutChatWideForRegressionTest();
		result.historyChatModeResizeCountBefore
			= firstUiHistory->layoutFullResizeCountForRegressionTest();
		controller->showPeerHistory(secondUiHistory);
		const auto switchedToSecondHistory = WaitForRegressionCondition(
			[&] {
				return (historyWidget->history() == secondUiHistory.get())
					   && historyWidget
							  ->historyTransitionFinishedForRegressionTest();
			},
			1500);
		result.chatSwitchTransitionsSettled
			= result.chatSwitchTransitionsSettled && switchedToSecondHistory;
		Core::App().settings().setAdaptiveForWide(false);
		const auto changedToNormalWhileSecondHistoryVisible
			= WaitForRegressionCondition(
				[&] { return !controller->adaptive().isChatWide(); }, 1500);
		result.historyChatModeChangedWhileHidden
			= result.historyChatModeInitiallyWide && switchedToSecondHistory
			  && changedToNormalWhileSecondHistoryVisible
			  && firstUiHistory->layoutChatWideForRegressionTest()
			  && (firstUiHistory->layoutFullResizeCountForRegressionTest()
				  == result.historyChatModeResizeCountBefore);
		controller->showPeerHistory(firstUiHistory);
		const auto returnedToFirstHistoryAndResized
			= WaitForRegressionCondition(
				[&] {
					return (historyWidget->history() == firstUiHistory.get())
						   && historyWidget
								  ->historyTransitionFinishedForRegressionTest()
						   && !firstUiHistory->layoutChatWideForRegressionTest()
						   && (firstUiHistory
								   ->layoutFullResizeCountForRegressionTest()
							   > result.historyChatModeResizeCountBefore);
				},
				1500);
		result.chatSwitchTransitionsSettled
			= result.chatSwitchTransitionsSettled
			  && returnedToFirstHistoryAndResized;
		result.historyChatModeResizeCountAfter
			= firstUiHistory->layoutFullResizeCountForRegressionTest();
		result.historyChatModeLayoutWideAfter
			= firstUiHistory->layoutChatWideForRegressionTest();
		result.historyChatModeInvalidationRebuilt
			= result.historyChatModeChangedWhileHidden
			  && returnedToFirstHistoryAndResized
			  && (result.historyChatModeResizeCountAfter
				  > result.historyChatModeResizeCountBefore);
		Core::App().settings().setAdaptiveForWide(originalAdaptiveForWide);
		controller->adaptive().setChatLayout(originalChatLayout);
		mainWindowWidget->showNormal();
		mainWindowWidget->setGeometry(originalWindowGeometry);
		mainWindowWidget->setWindowState(originalWindowState);
		QCoreApplication::processEvents();
	}
	auto chatSwitchSchedulerTimeline
		= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
	const auto chatSwitchSamplingSettled = [&] {
		chatSwitchSchedulerTimeline
			= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
		for (const auto &window : chatSwitchWindows) {
			if ((window.durationNanoseconds >= kMaxChatSwitchNanoseconds)
				&& SchedulerTraceForInterval(window,
											 chatSwitchSchedulerTimeline)
					   .capturePending) {
				return false;
			}
		}
		return true;
	};
	const auto chatSwitchSamplingCompleted
		= chatSwitchSamplingSettled()
		  || WaitForRegressionCondition(chatSwitchSamplingSettled, 1000);
	if (!chatSwitchSamplingCompleted) {
		std::fprintf(stderr, "Chat switch scheduler capture did not "
							 "complete within 1000 ms.\n");
	}
	chatSwitchSchedulerTimeline
		= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
	auto chatSwitchSchedulerSamples = std::vector<SchedulerTraceWindow>();
	chatSwitchSchedulerSamples.reserve(chatSwitchWindows.size());
	result.chatSwitchWorkWithinBudget
		= chatSwitchCpuClockAvailable && !chatSwitchWindows.empty();
	for (auto i = 0U; i != chatSwitchWindows.size(); ++i) {
		const auto schedulerSamples = SchedulerTraceForInterval(
			chatSwitchWindows[i], chatSwitchSchedulerTimeline);
		chatSwitchSchedulerSamples.push_back(schedulerSamples);
		const auto &schedulerTrace = schedulerSamples.trace;
		const auto &schedulerSampleOffsetsNanoseconds
			= schedulerSamples.sampleOffsetsNanoseconds;
		const auto estimate = EstimateMainThreadWork(
			chatSwitchWindows[i].mainThreadWorkNanoseconds,
			chatSwitchWindows[i].durationNanoseconds, schedulerSamples);
		const auto budgetAssessment = AssessMainThreadWorkBudget(
			estimate, chatSwitchWindows[i].mainThreadWorkNanoseconds,
			kMaxChatSwitchNanoseconds);
		const auto withinBudget = timingBudgetRun.Observe(
			budgetAssessment, chatSwitchWindows[i].durationNanoseconds,
			kMaxChatSwitchNanoseconds,
			chatSwitchWindows[i].startedAtSteadyNanoseconds);
		const auto runnerNoiseEligible
			= MainThreadWorkBudgetIsUntracedWallOverrun(
				budgetAssessment, chatSwitchWindows[i].durationNanoseconds,
				kMaxChatSwitchNanoseconds);
		const auto withinBudgetWithNoiseAllowance
			= withinBudget || runnerNoiseEligible;
		if ((chatSwitchWindows[i].durationNanoseconds
			 >= kMaxChatSwitchNanoseconds)
			&& !budgetAssessment.schedulerEvidenceAvailable) {
			const auto label = chatSwitchWindows[i].label.toUtf8();
			std::fprintf(
				stderr,
				"HARNESS ERROR: chat-switch scheduler trace unavailable: "
				"index=%zu label=%s window_start_steady_ns=%lld "
				"wall_ns=%lld main_thread_cpu_ns=%lld "
				"budget_ns=%lld runner_noise_eligible=%d "
				"runner_noise_cpu_limit_ns=%lld.\n",
				static_cast<std::size_t>(i), label.constData(),
				static_cast<long long>(
					chatSwitchWindows[i].startedAtSteadyNanoseconds),
				static_cast<long long>(
					chatSwitchWindows[i].durationNanoseconds),
				static_cast<long long>(
					chatSwitchWindows[i].mainThreadWorkNanoseconds),
				static_cast<long long>(kMaxChatSwitchNanoseconds),
				runnerNoiseEligible,
				static_cast<long long>(
					kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds));
		}
		if ((estimate.estimatedWorkNanoseconds >= kMaxChatSwitchNanoseconds)
			|| (chatSwitchWindows[i].durationNanoseconds
				>= kMaxChatSwitchNanoseconds)) {
			auto offsets = QStringList();
			for (const auto offset : schedulerSampleOffsetsNanoseconds) {
				offsets.push_back(QString::number(offset));
			}
			const auto startedAt = chatSwitchWindows[i]
									   .startedAt.toString(Qt::ISODateWithMs)
									   .toLatin1();
			const auto offsetsText = offsets.join(u',').toLatin1();
			std::fprintf(
				stderr,
				"Chat switch sample context: index=%zu started_at=%s "
				"offsets_ns=%s before=%c before_distance_ns=%lld "
				"after=%c after_distance_ns=%lld.\n",
				static_cast<std::size_t>(i), startedAt.constData(),
				offsetsText.constData(),
				schedulerSamples.before ? schedulerSamples.before->state : '-',
				static_cast<long long>(
					schedulerSamples.before
						? schedulerSamples.before->distanceNanoseconds
						: -1),
				schedulerSamples.after ? schedulerSamples.after->state : '-',
				static_cast<long long>(
					schedulerSamples.after
						? schedulerSamples.after->distanceNanoseconds
						: -1));
		}
		if ((estimate.blockedNanoseconds < 0)
			&& (chatSwitchWindows[i].durationNanoseconds
				>= kMaxChatSwitchNanoseconds)) {
			auto maxGap = qint64(0);
			for (auto j = std::size_t(1);
				 j < schedulerSampleOffsetsNanoseconds.size(); ++j) {
				maxGap = std::max(
					maxGap, schedulerSampleOffsetsNanoseconds[j]
								- schedulerSampleOffsetsNanoseconds[j - 1]);
			}
			std::fprintf(
				stderr,
				"Chat switch coverage: index=%zu samples=%zu first_ns=%lld "
				"last_ns=%lld max_gap_ns=%lld.\n",
				static_cast<std::size_t>(i),
				schedulerSampleOffsetsNanoseconds.size(),
				static_cast<long long>(
					schedulerSampleOffsetsNanoseconds.empty()
						? -1
						: schedulerSampleOffsetsNanoseconds.front()),
				static_cast<long long>(
					schedulerSampleOffsetsNanoseconds.empty()
						? -1
						: schedulerSampleOffsetsNanoseconds.back()),
				static_cast<long long>(maxGap));
		}
		if (i > 0) {
			result.maxChatSwitchEstimatedWorkNanoseconds
				= std::max(result.maxChatSwitchEstimatedWorkNanoseconds,
						   budgetAssessment.workNanoseconds);
		}
		if (i == 0) {
			result.initialHistorySelectionWithinBudget = withinBudget;
			result.initialHistorySelectionBlockedNanoseconds
				= estimate.blockedNanoseconds;
			result.initialHistorySelectionEstimatedWorkNanoseconds
				= budgetAssessment.workNanoseconds;
			result.initialHistorySelectionSchedulerTrace = schedulerTrace;
			result.initialHistorySelectionSchedulerSampleOffsetsNanoseconds
				= schedulerSampleOffsetsNanoseconds;
		} else {
			result.maxRecurringChatSwitchEstimatedWorkNanoseconds = std::max(
				result.maxRecurringChatSwitchEstimatedWorkNanoseconds,
				budgetAssessment.workNanoseconds);
		}
		if (i > 0) {
			result.chatSwitchWorkWithinBudget
				= result.chatSwitchWorkWithinBudget
				  && withinBudgetWithNoiseAllowance;
		}
		const auto traceLatin1 = schedulerTrace.isEmpty()
									 ? QByteArray("none")
									 : schedulerTrace.toLatin1();
		std::fprintf(
			stderr,
			"Cache chat switch work window: index=%zu peer_id=%lld "
			"wall_ns=%lld main_thread_cpu_ns=%lld "
			"blocked_estimate_ns=%lld estimated_work_ns=%lld "
			"budget_ns=%lld capture_pending=%d trace=%s within_budget=%d "
			"cpu_only_within_budget=%d scheduler_evidence_available=%d.\n",
			static_cast<std::size_t>(i),
			static_cast<long long>(
				chatSwitchWindows[i].label.section(u'=', -1).toLongLong()),
			static_cast<long long>(chatSwitchWindows[i].durationNanoseconds),
			static_cast<long long>(
				chatSwitchWindows[i].mainThreadWorkNanoseconds),
			static_cast<long long>(estimate.blockedNanoseconds),
			static_cast<long long>(budgetAssessment.workNanoseconds),
			static_cast<long long>(kMaxChatSwitchNanoseconds),
			schedulerSamples.capturePending, traceLatin1.constData(),
			withinBudget,
			MainThreadCpuWorkWithinBudget(
				chatSwitchWindows[i].mainThreadWorkNanoseconds,
				kMaxChatSwitchNanoseconds),
			budgetAssessment.schedulerEvidenceAvailable);
	}
	result.chatSwitchWorkWithinBudget
		= result.chatSwitchWorkWithinBudget && timingBudgetRun.WithinBudget();
	result.chatSwitchSchedulerPreemptionProven
		= chatSwitchCpuClockAvailable && chatSwitchProcessCpuClockAvailable;
	for (auto i = 0U; i != chatSwitchWindows.size(); ++i) {
		if (chatSwitchWindows[i].durationNanoseconds
			< kMaxChatSwitchNanoseconds) {
			continue;
		}
		const auto proof = MainThreadWorkIntervalHasSchedulerProof(
			chatSwitchWindows[i], chatSwitchSchedulerSamples[i].trace,
			chatSwitchSchedulerSamples[i].sampleOffsetsNanoseconds,
			chatSwitchProcessCpuClockAvailable, kMaxChatSwitchNanoseconds,
			kMaxChatSwitchNanoseconds,
			kMaxSchedulerProofOtherThreadWorkNanoseconds);
		result.chatSwitchSchedulerPreemptionProven
			= result.chatSwitchSchedulerPreemptionProven && proof;
		if (i == 0) {
			result.initialHistorySelectionSchedulerPreemptionProven = proof;
		}
	}
	auto slowHydrationEvidence
		= std::vector<std::optional<Core::UiStallWatchdog::StallEvidence>>(
			slowHydrationCallbacks.size());
	const auto findSlowHydrationEvidence = [&] {
		const auto evidence
			= Core::UiStallWatchdog::RecentStallEvidenceForTesting();
		for (auto i = 0U; i != slowHydrationCallbacks.size(); ++i) {
			if (!slowHydrationEvidence[i]) {
				slowHydrationEvidence[i] = FindMatchingMainThreadWorkEvidence(
					slowHydrationCallbacks[i], evidence,
					kMaxChatSwitchNanoseconds, 10);
			}
		}
		return std::all_of(
			begin(slowHydrationEvidence), end(slowHydrationEvidence),
			[](const auto &matching) { return matching.has_value(); });
	};
	const auto slowHydrationEvidenceMatched
		= slowHydrationCallbacks.empty()
		  || WaitForRegressionCondition(findSlowHydrationEvidence, 1000);
	result.hydrationSchedulerPreemptionProven
		= slowHydrationCallbacks.empty()
		  || (hydrationCpuClockAvailable && hydrationProcessCpuClockAvailable
			  && slowHydrationEvidenceMatched
			  && AllMainThreadWorkIntervalsHaveSchedulerProof(
				  slowHydrationCallbacks, slowHydrationEvidence,
				  hydrationProcessCpuClockAvailable, kMaxChatSwitchNanoseconds,
				  kMaxChatSwitchNanoseconds,
				  kMaxSchedulerProofOtherThreadWorkNanoseconds));
	auto slowAttachMenuCallbackEvidence
		= std::vector<std::optional<Core::UiStallWatchdog::StallEvidence>>(
			slowAttachMenuCallbacks.size());
	const auto findSlowAttachMenuCallbackEvidence = [&] {
		const auto evidence
			= Core::UiStallWatchdog::RecentStallEvidenceForTesting();
		for (auto i = 0U; i != slowAttachMenuCallbacks.size(); ++i) {
			if (!slowAttachMenuCallbackEvidence[i]) {
				slowAttachMenuCallbackEvidence[i]
					= FindMatchingMainThreadWorkEvidence(
						slowAttachMenuCallbacks[i], evidence,
						kMaxChatSwitchNanoseconds, 10);
			}
		}
		return std::all_of(
			begin(slowAttachMenuCallbackEvidence),
			end(slowAttachMenuCallbackEvidence),
			[](const auto &matching) { return matching.has_value(); });
	};
	const auto slowAttachMenuCallbackEvidenceMatched
		= slowAttachMenuCallbacks.empty()
		  || WaitForRegressionCondition(findSlowAttachMenuCallbackEvidence,
										1000);
	result.attachMenuSchedulerPreemptionProven
		= slowAttachMenuCallbackEvidenceMatched
		  && AllMainThreadWorkIntervalsHaveSchedulerProof(
			  slowAttachMenuCallbacks, slowAttachMenuCallbackEvidence, true,
			  kMaxChatSwitchNanoseconds, kMaxChatSwitchNanoseconds,
			  kMaxSchedulerProofOtherThreadWorkNanoseconds);
	const auto schedulerEvidenceRecords
		= Core::UiStallWatchdog::RecentStallEvidenceForTesting();
	const auto attachMenuSchedulerTimeline
		= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
	auto attachMenuWorkSeen = std::array<bool, 4>();
	for (const auto &callback : attachMenuCallbacks) {
		const auto schedulerSamples
			= SchedulerTraceForInterval(callback, attachMenuSchedulerTimeline);
		const auto estimate = EstimateMainThreadWork(
			callback.mainThreadWorkNanoseconds, callback.durationNanoseconds,
			schedulerSamples.trace, schedulerSamples.sampleOffsetsNanoseconds,
			schedulerSamples.before, schedulerSamples.after);
		const auto budgetAssessment = AssessMainThreadWorkBudget(
			estimate, callback.mainThreadWorkNanoseconds,
			kMaxChatSwitchNanoseconds);
		const auto withinBudget = timingBudgetRun.Observe(
			budgetAssessment, callback.durationNanoseconds,
			kMaxChatSwitchNanoseconds, callback.startedAtSteadyNanoseconds);
		const auto runnerNoiseEligible
			= MainThreadWorkBudgetIsUntracedWallOverrun(
				budgetAssessment, callback.durationNanoseconds,
				kMaxChatSwitchNanoseconds);
		auto offsets = QStringList();
		for (const auto offset : schedulerSamples.sampleOffsetsNanoseconds) {
			offsets.push_back(QString::number(offset));
		}
		const auto label = callback.label.toUtf8();
		const auto trace = schedulerSamples.trace.isEmpty()
							   ? QByteArray("none")
							   : schedulerSamples.trace.toLatin1();
		const auto offsetsText = offsets.join(u',').toLatin1();
		if ((callback.durationNanoseconds >= kMaxChatSwitchNanoseconds)
			&& !budgetAssessment.schedulerEvidenceAvailable) {
			std::fprintf(
				stderr,
				"HARNESS ERROR: attach-menu scheduler trace unavailable: "
				"label=%s window_start_steady_ns=%lld wall_ns=%lld "
				"main_thread_cpu_ns=%lld budget_ns=%lld "
				"runner_noise_eligible=%d runner_noise_cpu_limit_ns=%lld.\n",
				label.constData(),
				static_cast<long long>(callback.startedAtSteadyNanoseconds),
				static_cast<long long>(callback.durationNanoseconds),
				static_cast<long long>(callback.mainThreadWorkNanoseconds),
				static_cast<long long>(kMaxChatSwitchNanoseconds),
				runnerNoiseEligible,
				static_cast<long long>(
					kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds));
		}
		std::fprintf(
			stderr,
			"Attach menu callback work window: label=%s "
			"window_start_steady_ns=%lld wall_ns=%lld "
			"main_thread_cpu_ns=%lld blocked_estimate_ns=%lld "
			"estimated_work_ns=%lld budget_ns=%lld trace=%s offsets_ns=%s "
			"before=%c before_distance_ns=%lld after=%c "
			"after_distance_ns=%lld within_budget=%d "
			"cpu_only_within_budget=%d runner_noise_eligible=%d "
			"scheduler_evidence_available=%d.\n",
			label.constData(),
			static_cast<long long>(callback.startedAtSteadyNanoseconds),
			static_cast<long long>(callback.durationNanoseconds),
			static_cast<long long>(callback.mainThreadWorkNanoseconds),
			static_cast<long long>(estimate.blockedNanoseconds),
			static_cast<long long>(budgetAssessment.workNanoseconds),
			static_cast<long long>(kMaxChatSwitchNanoseconds),
			trace.constData(), offsetsText.constData(),
			schedulerSamples.before ? schedulerSamples.before->state : '-',
			static_cast<long long>(
				schedulerSamples.before
					? schedulerSamples.before->distanceNanoseconds
					: -1),
			schedulerSamples.after ? schedulerSamples.after->state : '-',
			static_cast<long long>(
				schedulerSamples.after
					? schedulerSamples.after->distanceNanoseconds
					: -1),
			withinBudget,
			MainThreadCpuWorkWithinBudget(callback.mainThreadWorkNanoseconds,
										  kMaxChatSwitchNanoseconds),
			runnerNoiseEligible, budgetAssessment.schedulerEvidenceAvailable);
		qint64 *destination = nullptr;
		bool *seen = nullptr;
		if (callback.label == u"first hover callback"_q) {
			destination = &result.attachMenuFirstHoverEstimatedWorkNanoseconds;
			seen = &attachMenuWorkSeen[0];
		} else if (callback.label == u"cached hover callback"_q) {
			destination = &result.attachMenuHoverEstimatedWorkNanoseconds;
			seen = &attachMenuWorkSeen[1];
		} else if (callback.label == u"invalidation hover callback"_q) {
			destination
				= &result.attachMenuInvalidationEstimatedWorkNanoseconds;
			seen = &attachMenuWorkSeen[2];
		} else if (callback.label.startsWith(u"uncached peer "_q)) {
			destination
				= &result.attachMenuUncachedPeerEstimatedWorkNanoseconds;
			seen = &attachMenuWorkSeen[3];
		}
		if (destination && seen) {
			if (!*seen) {
				*destination = budgetAssessment.workNanoseconds;
				*seen = true;
			} else {
				AccumulateMainThreadWorkEstimate(
					*destination, budgetAssessment.workNanoseconds);
			}
		}
	}
	result.schedulerEvidenceSkippedRecords
		= CountMalformedStallEvidenceRecords(schedulerEvidenceRecords);
	const auto attachMenuEvidenceDiagnostics
		= BuildSchedulerEvidenceDiagnostics(
			schedulerEvidenceRecords, slowAttachMenuCallbacks,
			slowAttachMenuCallbackEvidence, kMaxChatSwitchNanoseconds,
			kMaxChatSwitchNanoseconds,
			kMaxSchedulerProofOtherThreadWorkNanoseconds);
	const auto hydrationEvidenceDiagnostics = BuildSchedulerEvidenceDiagnostics(
		schedulerEvidenceRecords, slowHydrationCallbacks, slowHydrationEvidence,
		kMaxChatSwitchNanoseconds, kMaxChatSwitchNanoseconds,
		kMaxSchedulerProofOtherThreadWorkNanoseconds);
	result.schedulerEvidenceUnmatchedCallbacks
		= attachMenuEvidenceDiagnostics.unmatchedCallbacks
		  + hydrationEvidenceDiagnostics.unmatchedCallbacks;
	result.schedulerEvidenceCallbacksWithoutProof
		= attachMenuEvidenceDiagnostics.callbacksWithoutProof
		  + hydrationEvidenceDiagnostics.callbacksWithoutProof;
	result.schedulerEvidenceCallbackNamesWithoutProof
		= attachMenuEvidenceDiagnostics.callbackNamesWithoutProof;
	if (!result.schedulerEvidenceCallbackNamesWithoutProof.isEmpty()
		&& !attachMenuEvidenceDiagnostics.callbackNamesWithoutProof.isEmpty()) {
		result.schedulerEvidenceCallbackNamesWithoutProof += u", "_q;
	}
	result.schedulerEvidenceCallbackNamesWithoutProof
		+= attachMenuEvidenceDiagnostics.callbackNamesWithoutProof;
	if (!result.schedulerEvidenceCallbackNamesWithoutProof.isEmpty()
		&& !hydrationEvidenceDiagnostics.callbackNamesWithoutProof.isEmpty()) {
		result.schedulerEvidenceCallbackNamesWithoutProof += u", "_q;
	}
	result.schedulerEvidenceCallbackNamesWithoutProof
		+= hydrationEvidenceDiagnostics.callbackNamesWithoutProof;
	result.maxStallNanoseconds = std::max(
		std::max(std::max(result.maxHydrationNanoseconds,
						  result.maxChatSwitchMainThreadWorkNanoseconds),
				 std::max(result.attachMenuFirstHoverCallbackCpuNanoseconds,
						  result.attachMenuUncachedPeerCallbackCpuNanoseconds)),
		std::max(result.attachMenuHoverNanoseconds,
				 result.attachMenuInvalidationCallbackCpuNanoseconds));
	result.cachedDocuments = int(mediaViews.size());
	const auto groupCallBarDeferred
		= GroupCallBarDeferredButtonRegressionPasses();
	const auto contactStatusRequestText
		= ContactStatusRequestTextRegressionPasses(controller);
	std::fprintf(stderr, "Group call bar deferred button: passed=%d.\n",
				 groupCallBarDeferred);
	std::fprintf(stderr, "Contact status deferred request text: passed=%d.\n",
				 contactStatusRequestText);
	result.passed
		= completed && !timedOut && (result.reactions == kReactionCount)
		  && (result.attachMenuBotCount >= 20)
		  && (result.hydratedDocuments
			  == kReactionCount * kDocumentsPerReaction)
		  && (result.chatSwitches == kExpectedChatSwitches)
		  && result.dialogHistoriesReady && result.syntheticHistoriesReady
		  && (result.cachedDocuments
			  == (kReactionCount / 2 + 1) * kDocumentsPerReaction)
		  && result.historyScaleInvalidationRebuilt
		  && result.historyChatModeInvalidationRebuilt && groupCallBarDeferred
		  && groupCallBarCreationPassed && contactStatusRequestText
		  && MainThreadCpuWorkWithinBudget(
			  result.attachMenuFirstHoverCallbackCpuNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && result.attachMenuCacheReused
		  && MainThreadCpuWorkWithinBudget(result.attachMenuHoverNanoseconds,
										   kMaxChatSwitchNanoseconds)
		  && result.attachMenuInvalidationRebuilt
		  && MainThreadCpuWorkWithinBudget(
			  result.attachMenuInvalidationCallbackCpuNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && result.attachMenuBuildDeferredUntilHover
		  && result.attachMenuUncachedPeersReady
		  && MainThreadCpuWorkWithinBudget(
			  result.attachMenuUncachedPeerCallbackCpuNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && MainThreadEstimatedWorkWithinBudget(
			  result.attachMenuFirstHoverEstimatedWorkNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && MainThreadEstimatedWorkWithinBudget(
			  result.attachMenuHoverEstimatedWorkNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && MainThreadEstimatedWorkWithinBudget(
			  result.attachMenuInvalidationEstimatedWorkNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && MainThreadEstimatedWorkWithinBudget(
			  result.attachMenuUncachedPeerEstimatedWorkNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && result.attachMenuCacheBounded && result.chatSwitchComposeUiReused
		  && result.fieldAutocompleteSuggestionsReady
		  && result.botCommandsShownWhileFieldUnfocused
		  && result.pendingRevealStartedAfterControlsGeometry
		  && result.minimizedRestore && hydrationCpuClockAvailable
		  && result.initialHistoryWindowActivated
		  && result.chatSwitchWindowsActivated
		  && (result.maxHydrationMainThreadWorkNanoseconds >= 0)
		  && MainThreadCpuWorkWithinBudget(
			  result.maxHydrationMainThreadWorkNanoseconds,
			  kMaxChatSwitchNanoseconds)
		  && chatSwitchCpuClockAvailable
		  && (result.maxChatSwitchMainThreadWorkNanoseconds >= 0)
		  && (result.maxChatSwitchIndex >= 0)
		  && (result.maxChatSwitchPeerId >= 0)
		  && result.chatSwitchWorkWithinBudget
		  && (result.maxRecurringChatSwitchMainThreadWorkNanoseconds >= 0)
		  && (result.maxRecurringChatSwitchEstimatedWorkNanoseconds >= 0)
		  && (result.maxRecurringChatSwitchEstimatedWorkNanoseconds
			  < kMaxChatSwitchNanoseconds)
		  && MainThreadBlockedWorkBudgetRegressionPasses();
	regressionSettings.setTabbedSelectorSectionEnabled(
		originalTabbedSelectorSectionEnabled);
	regressionSettings.setThirdSectionInfoEnabled(
		originalThirdSectionInfoEnabled);
	controller->updateColumnLayout();
	QCoreApplication::processEvents();
	return result;
}

constexpr auto kMaxHandlerNanoseconds = qint64(50'000'000);

struct FirstDialogsHandlerRegressionResult final {
	int requests = 0;
	int processedChats = 0;
	int processedDialogs = 0;
	int processedMessages = 0;
	int processedDocuments = 0;
	int cacheWalks = -1;
	qint64 handlerNanoseconds = -1;
	qint64 handlerMainThreadCpuNanoseconds = -1;
	qint64 handlerBlockedEstimateNanoseconds = -1;
	qint64 handlerEstimatedWorkNanoseconds = -1;
	QString handlerSchedulerTrace;
	std::vector<qint64> handlerSchedulerSampleOffsetsNanoseconds;
	bool handlerWithinBudget = false;
	bool handlerCpuOnlyWithinBudget = false;
	bool handlerRunnerNoiseEligible = false;
	bool responseParsed = false;
	bool passed = false;
};

[[nodiscard]] MTPMessage RegressionDialogsDocumentMessage(ChatId chatId,
														  int messageId,
														  int64 documentId) {
	using MessageFlag = MTPDmessage::Flag;
	using MediaFlag = MTPDmessageMediaDocument::Flag;
	return MTP_message(
		MTP_flags(MessageFlag::f_from_id | MessageFlag::f_media),
		MTP_int(messageId), peerToMTP(peerFromUser(UserId(1))), MTPint(),
		MTPstring(), peerToMTP(peerFromChat(chatId)), MTPPeer(),
		MTPMessageFwdHeader(), MTP_long(0), MTPlong(), MTPPeer(),
		MTPMessageReplyHeader(), MTP_int(1),
		MTP_string(u"cache dialog probe"_q),
		MTP_messageMediaDocument(MTP_flags(MediaFlag::f_document),
								 RegressionReactionDocument(documentId),
								 MTPVector<MTPDocument>(), MTPPhoto(), MTPint(),
								 MTPint()),
		MTPReplyMarkup(), MTP_vector<MTPMessageEntity>(), MTP_int(0),
		MTP_int(0), MTPMessageReplies(), MTP_int(0), MTPstring(), MTPlong(),
		MTPMessageReactions(), MTPVector<MTPRestrictionReason>(), MTP_int(0),
		MTPint(), MTPlong(), MTPFactCheck(), MTPint(), MTPlong(),
		MTPSuggestedPost(), MTPint(), MTPstring(), MTPRichMessage());
}

[[maybe_unused, nodiscard]] FirstDialogsHandlerRegressionResult
RunFirstDialogsHandlerLatencyRegression(
	not_null<Main::Account *> account,
	MainThreadWorkBudgetRun &timingBudgetRun) {
	auto result = FirstDialogsHandlerRegressionResult();
	constexpr auto kMessageCount = 73;
	constexpr auto kFirstChatMessageCount = (kMessageCount + 1) / 2;
	constexpr auto kSecondChatMessageCount = kMessageCount / 2;
	constexpr auto kDialogUnreadCount = 7;
	const auto firstChatId = ChatId(1051);
	const auto secondChatId = ChatId(1052);
	const auto firstPeerId = peerFromChat(firstChatId);
	const auto secondPeerId = peerFromChat(secondChatId);
	auto &session = account->session();
	auto &data = session.data();
	auto capture = ChannelSaveRequestCapture{
		.instance = &account->mtp(),
	};
	const auto restoreCapture = gsl::finally(
		[previous = std::exchange(gChannelSaveRequestCapture, &capture)] {
			gChannelSaveRequestCapture = previous;
		});
	session.api().requestDialogs(nullptr);
	const auto request
		= std::find_if(capture.requests.begin(), capture.requests.end(),
					   [](const auto &entry) {
						   return static_cast<uint32>(entry.body.front())
								  == mtpc_messages_getDialogs;
					   });
	result.requests
		= int(std::count_if(capture.requests.begin(), capture.requests.end(),
							[](const auto &entry) {
								return static_cast<uint32>(entry.body.front())
									   == mtpc_messages_getDialogs;
							}));
	if (request == capture.requests.end()) {
		return result;
	}
	auto messages = QVector<MTPMessage>();
	messages.reserve(kMessageCount);
	for (auto i = 0; i != kMessageCount; ++i) {
		const auto chatId = (i % 2) ? secondChatId : firstChatId;
		messages.push_back(RegressionDialogsDocumentMessage(
			chatId, (i / 2) + 1, int64(300'000 + i)));
	}
	const auto notifySettings = MTP_peerNotifySettings(
		MTP_flags(MTPDpeerNotifySettings::Flags()), MTP_boolFalse(),
		MTP_boolFalse(), MTP_int(0), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault(),
		MTP_boolFalse(), MTP_boolFalse(), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault());
	auto reply = mtpBuffer();
	const auto dialogs = MTPmessages_Dialogs(MTP_messages_dialogsSlice(
		MTP_int(2),
		MTP_vector<MTPDialog>(
			{MTP_dialog(MTP_flags(0), peerToMTP(firstPeerId),
						MTP_int(kFirstChatMessageCount), MTP_int(0), MTP_int(0),
						MTP_int(kDialogUnreadCount), MTP_int(0), MTP_int(0),
						MTP_int(0), notifySettings, MTPint(), MTPDraftMessage(),
						MTPint(), MTPint()),
			 MTP_dialog(MTP_flags(0), peerToMTP(secondPeerId),
						MTP_int(kSecondChatMessageCount), MTP_int(0),
						MTP_int(0), MTP_int(kDialogUnreadCount - 1), MTP_int(0),
						MTP_int(0), MTP_int(0), notifySettings, MTPint(),
						MTPDraftMessage(), MTPint(), MTPint())}),
		MTP_vector<MTPMessage>(std::move(messages)),
		MTP_vector<MTPChat>(
			{MTP_chat(MTP_flags(MTPDchat::Flags()), MTP_long(firstChatId.bare),
					  MTP_string(u"Cache dialog regression"_q),
					  MTP_chatPhotoEmpty(), MTP_int(2), MTP_int(1), MTP_int(1),
					  MTPInputChannel(), MTPChatAdminRights(),
					  MTPChatBannedRights()),
			 MTP_chat(MTP_flags(MTPDchat::Flags()), MTP_long(secondChatId.bare),
					  MTP_string(u"Cache dialog regression"_q),
					  MTP_chatPhotoEmpty(), MTP_int(2), MTP_int(1), MTP_int(1),
					  MTPInputChannel(), MTPChatAdminRights(),
					  MTPChatBannedRights())}),
		MTP_vector<MTPUser>({RegressionUser(UserId(1), true, QString())})));
	dialogs.write(reply);
	const auto response = MTP::Response{
		.reply = std::move(reply),
		.requestId = request->id,
	};
	const auto handlerStartedAt = QDateTime::currentDateTime();
	const auto handlerStartedAtSteadyNanoseconds
		= std::chrono::duration_cast<std::chrono::nanoseconds>(
			  std::chrono::steady_clock::now().time_since_epoch())
			  .count();
	const auto handlerMainThreadBefore = MainThreadCpuTimeNanoseconds();
	auto timer = QElapsedTimer();
	timer.start();
	auto done = std::move(request->callbacks.done);
	result.responseParsed = done && done(response);
	result.handlerNanoseconds = timer.nsecsElapsed();
	const auto handlerMainThreadAfter = MainThreadCpuTimeNanoseconds();
	if (handlerMainThreadBefore && handlerMainThreadAfter) {
		result.handlerMainThreadCpuNanoseconds = std::max(
			qint64(0), *handlerMainThreadAfter - *handlerMainThreadBefore);
	}
	const auto handlerInterval = MainThreadWorkInterval{
		handlerStartedAt,
		result.handlerNanoseconds,
		result.handlerMainThreadCpuNanoseconds,
		-1,
		u"messages.getDialogs response handler"_q,
		handlerStartedAtSteadyNanoseconds,
		handlerMainThreadAfter.value_or(-1),
	};
	auto handlerSchedulerTimeline
		= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
	const auto handlerCaptureSettled = [&] {
		handlerSchedulerTimeline
			= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
		return !SchedulerTraceForInterval(handlerInterval,
										  handlerSchedulerTimeline)
					.capturePending;
	};
	const auto handlerCaptureComplete
		= (result.handlerNanoseconds < kMaxHandlerNanoseconds)
		  || handlerCaptureSettled()
		  || WaitForRegressionCondition(handlerCaptureSettled, 1000);
	const auto handlerSchedulerSamples
		= handlerCaptureComplete
			  ? SchedulerTraceForInterval(
					handlerInterval,
					Core::UiStallWatchdog::RecentSchedulerSamplesForTesting())
			  : MarkSchedulerTraceCapturePending(SchedulerTraceForInterval(
					handlerInterval, handlerSchedulerTimeline));
	result.handlerSchedulerTrace = handlerSchedulerSamples.trace;
	result.handlerSchedulerSampleOffsetsNanoseconds
		= handlerSchedulerSamples.sampleOffsetsNanoseconds;
	const auto handlerEstimate = EstimateMainThreadWork(
		result.handlerMainThreadCpuNanoseconds, result.handlerNanoseconds,
		handlerSchedulerSamples);
	const auto handlerBudgetAssessment = AssessMainThreadWorkBudget(
		handlerEstimate, result.handlerMainThreadCpuNanoseconds,
		kMaxHandlerNanoseconds);
	result.handlerWithinBudget = timingBudgetRun.Observe(
		handlerBudgetAssessment, result.handlerNanoseconds,
		kMaxHandlerNanoseconds, handlerStartedAtSteadyNanoseconds);
	result.handlerRunnerNoiseEligible
		= MainThreadWorkBudgetIsUntracedWallOverrun(handlerBudgetAssessment,
													result.handlerNanoseconds,
													kMaxHandlerNanoseconds);
	result.handlerCpuOnlyWithinBudget = MainThreadCpuWorkWithinBudget(
		result.handlerMainThreadCpuNanoseconds, kMaxHandlerNanoseconds);
	result.handlerBlockedEstimateNanoseconds
		= handlerEstimate.blockedNanoseconds;
	result.handlerEstimatedWorkNanoseconds
		= handlerBudgetAssessment.workNanoseconds;
	if ((result.handlerNanoseconds >= kMaxHandlerNanoseconds)
		&& !handlerBudgetAssessment.schedulerEvidenceAvailable) {
		std::fprintf(
			stderr,
			"HARNESS ERROR: getDialogs scheduler trace unavailable: "
			"window_start_steady_ns=%lld wall_ns=%lld main_thread_cpu_ns=%lld "
			"budget_ns=%lld runner_noise_eligible=%d "
			"runner_noise_cpu_limit_ns=%lld.\n",
			static_cast<long long>(handlerStartedAtSteadyNanoseconds),
			static_cast<long long>(result.handlerNanoseconds),
			static_cast<long long>(result.handlerMainThreadCpuNanoseconds),
			static_cast<long long>(kMaxHandlerNanoseconds),
			result.handlerRunnerNoiseEligible,
			static_cast<long long>(
				kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds));
	}
	if (const auto chat = data.chatLoaded(firstChatId)) {
		result.processedChats += (chat->name() == u"Cache dialog regression"_q);
	}
	if (const auto chat = data.chatLoaded(secondChatId)) {
		result.processedChats += (chat->name() == u"Cache dialog regression"_q);
	}
	const auto firstHistory = data.history(firstPeerId);
	const auto secondHistory = data.history(secondPeerId);
	result.processedDialogs
		= firstHistory->folderKnown()
		  && (firstHistory->unreadCount() == kDialogUnreadCount)
		  && (firstHistory->lastMessage()
			  == data.message(firstPeerId, MsgId(kFirstChatMessageCount)))
		  && secondHistory->folderKnown()
		  && (secondHistory->unreadCount() == kDialogUnreadCount - 1)
		  && (secondHistory->lastMessage()
			  == data.message(secondPeerId, MsgId(kSecondChatMessageCount)));
	const auto countMessages = [&](PeerId peerId, int count) {
		for (auto i = 1; i <= count; ++i) {
			if (const auto item = data.message(peerId, MsgId(i))) {
				++result.processedMessages;
				if (item->media() && item->media()->document()) {
					++result.processedDocuments;
				}
			}
		}
	};
	countMessages(firstPeerId, kFirstChatMessageCount);
	countMessages(secondPeerId, kSecondChatMessageCount);
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
	result.cacheWalks = Core::MacProtectedPath::CachePathWalkCountForTesting();
#endif
	result.passed
		= (result.requests == 1) && result.responseParsed
		  && (result.processedChats == 2) && result.processedDialogs
		  && (result.processedMessages == kMessageCount)
		  && (result.processedDocuments == kMessageCount)
		  && (result.cacheWalks == 2)
		  && (result.handlerWithinBudget || result.handlerRunnerNoiseEligible);
	return result;
}

void RunAuthenticatedCacheSymlinkCases(
	Main::Domain &domain, const ProtectedCacheFixtures &fixtures,
	not_null<Main::Account *> pinned, const QString &pinnedCachePath,
	const QString &pinnedMediaCachePath,
	std::shared_ptr<NativeLifecycleResults> nativeLifecycleResults) {
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
	const auto accountFallback = not_null<Main::Account *>(&domain.active());
#endif
	if (Core::MacProtectedPath::IntegrationTestActive()) {
		nativeLifecycleResults->StartCase("authenticated-cache-file-symlinks");
		pinned->session().data().cache().sync();
		pinned->session().data().cacheBigFile().sync();
		const auto cacheFileRefused = !Core::MacProtectedPath::CheckCachePath(
			pinnedCachePath, "Tests::ProtectedCache::file");
		const auto mediaCacheFileRefused
			= !Core::MacProtectedPath::CheckCachePath(
				pinnedMediaCachePath, "Tests::ProtectedCache::media-file");
		const auto openedLogStaysOnAuthorizedFile
			= RunOpenedLogDescriptorSymlinkRegression(
				fixtures.logWriteTarget + "/marker", false);
		const auto openedDebugLogStaysOnAuthorizedFile
			= RunOpenedLogDescriptorSymlinkRegression(
				fixtures.logWriteTarget + "/marker", true);
		std::fprintf(stderr,
					 "Open log descriptor symlink regression: passed=%d "
					 "debug_passed=%d.\n",
					 openedLogStaysOnAuthorizedFile,
					 openedDebugLogStaysOnAuthorizedFile);
		const auto cacheFilesPassed = cacheFileRefused && mediaCacheFileRefused
									  && openedLogStaysOnAuthorizedFile
									  && openedDebugLogStaysOnAuthorizedFile;
		nativeLifecycleResults->Report("authenticated-cache-file-symlinks",
									   cacheFilesPassed);
		if (cacheFilesPassed) {
			std::fprintf(stderr,
						 "Authenticated cache regression passed: root, "
						 "directory, and file "
						 "symlinks refused for cache and media_cache.\n");
		}
	} else {
		nativeLifecycleResults->Skip("authenticated-cache-file-symlinks",
									 "protected-path-integration-disabled");
	}
	if (qEnvironmentVariableIsSet(
			"TDESKTOP_UI_STALL_WATCHDOG_CACHE_REGRESSION")) {
		static auto ran = false;
		if (!std::exchange(ran, true)) {
			nativeLifecycleResults->StartCase("cache-path-watchdog-regression");
			auto passed = false;
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
			const auto selfId = UserId(1);
			const auto watched = domain.add(MTP::Environment::Production);
			auto accountCleanup
				= RegressionAccountCleanup(domain, watched, accountFallback);
			watched->mtp().stopForServerEnrollment();
			watched->setSessionUserId(selfId);
			const auto cachePath = watched->local().cachePath();
			const auto fixture
				= QDir(cachePath).filePath("watchdog-cache-regression");
			auto seeded = QDir().mkpath(fixture);
			for (auto i = 0; seeded && i != 125; ++i) {
				seeded = QDir().mkpath(
					QDir(fixture).filePath(u"directory-%1"_q.arg(i)));
			}
			for (auto i = 0; seeded && i != 169; ++i) {
				const auto parent
					= QDir(fixture).filePath(u"directory-%1"_q.arg(i % 125));
				auto file = QFile(QDir(parent).filePath(u"file-%1"_q.arg(i)));
				seeded = file.open(QIODevice::WriteOnly)
						 && (file.write("fixture") == 7);
			}
			passed = seeded
					 && watched->createSession(
						 RegressionUser(selfId, true, QString()),
						 std::make_unique<Main::SessionSettings>());
			if (passed) {
				auto &data = watched->session().data();
				passed
					= WaitForRegressionCondition(
						  [&] {
							  return data.cacheInitializationFinishedForTesting(
								  false);
						  },
						  10'000)
					  && data.cacheInitializationAllowedForTesting(false)
					  && data.cacheIfAllowed();
			}
			QCoreApplication::processEvents();
			QCoreApplication::sendPostedEvents();
			QCoreApplication::processEvents();
			Logs::writeMain("UI stall watchdog cache regression begin");
			const auto before = Core::UiStallWatchdog::StallCount();
			auto accesses = 0;
			auto timer = QElapsedTimer();
			timer.start();
			for (auto i = 0; passed && i != 292; ++i) {
				if (!watched->session().data().cacheIfAllowed()) {
					break;
				}
				++accesses;
			}
			const auto duration = timer.nsecsElapsed();
			const auto stalls = Core::UiStallWatchdog::StallCount() - before;
			Logs::writeMain("UI stall watchdog cache regression end");
			passed = passed && (accesses == 292) && (duration < 30'000'000)
					 && !stalls;
			std::fprintf(stderr,
						 "Cache watchdog regression: seeded_directories=125 "
						 "seeded_files=169 cache_accesses=%d duration_ns=%lld "
						 "stalls=%llu.\n",
						 accesses, static_cast<long long>(duration),
						 static_cast<unsigned long long>(stalls));
			passed = passed && accountCleanup.cleanup();
#endif // Q_OS_MAC && TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST
			nativeLifecycleResults->Report("cache-path-watchdog-regression",
										   passed);
		}
	}
	if (Core::MacProtectedPath::IntegrationTestActive()) {
#if defined(Q_OS_MAC) && defined(TDESKTOP_MAC_PROTECTED_PATH_INTEGRATION_TEST)
		const auto selfId = UserId(1);
		const auto seedCacheTree = [](const QString &path) {
			auto directories = std::vector<QString>();
			for (auto i = 0; i != 125; ++i) {
				const auto directory = QDir(path).filePath(
					u"cache-access-regression/%1"_q.arg(i));
				if (!QDir().mkpath(directory)) {
					return false;
				}
				directories.push_back(directory);
			}
			for (auto i = 0; i != 169; ++i) {
				const auto parent
					= (i < int(directories.size()))
						  ? directories[i]
						  : QDir(path).filePath("cache-access-regression");
				auto file = QFile(QDir(parent).filePath(u"file-%1"_q.arg(i)));
				if (!file.open(QIODevice::WriteOnly)
					|| (file.write("fixture") != 7)) {
					return false;
				}
			}
			return true;
		};
		const auto authenticatedCacheOnly = qEnvironmentVariableIsSet(
			"TDESKTOP_AUTH_LIFECYCLE_REGRESSION_CACHE_ONLY");
		auto timingBudgetRun = MainThreadWorkBudgetRun();
		for (const auto mediaCache : {false, true}) {
			const auto caseName = mediaCache ? "media-cache-access-no-walk"
											 : "cache-access-no-walk";
			nativeLifecycleResults->StartCase(caseName);
			if (!authenticatedCacheOnly) {
				nativeLifecycleResults->Skip(caseName,
											 "dedicated-cache-regression");
				continue;
			}
			const auto guarded = domain.add(MTP::Environment::Production);
			auto accountCleanup
				= RegressionAccountCleanup(domain, guarded, accountFallback);
			const auto guardedWeak = base::make_weak(guarded.get());
			guarded->mtp().stopForServerEnrollment();
			guarded->setSessionUserId(selfId);
			const auto seeded
				= seedCacheTree(guarded->local().cachePath())
				  && seedCacheTree(guarded->local().cacheBigFilePath());
			if (!seeded) {
				nativeLifecycleResults->Report(caseName, false);
				continue;
			}
			const auto closedCachePath
				= mediaCache ? guarded->local().cacheBigFilePath()
							 : guarded->local().cachePath();
			const auto cacheSettings
				= mediaCache ? guarded->local().cacheBigFileSettings()
							 : guarded->local().cacheSettings();
			auto markerVersion = qint32(-1);
			auto cacheOpened = false;
			auto closedClear = false;
			auto markerWritten = false;
			{
				auto existing
					= Storage::Cache::Database(closedCachePath, cacheSettings);
				cacheOpened = OpenCache(existing, guarded, mediaCache);
				existing.close();
				existing.sync();
				closedClear = CacheOperationSucceeded(
					AwaitCacheCallback<Storage::Cache::Error>(
						[&](auto done) { existing.clear(std::move(done)); }));
				closedClear = closedClear && WaitForCacheCleaner(existing);
				auto marker = QFile(QDir(closedCachePath).filePath("version"));
				markerWritten
					= marker.open(QIODevice::ReadOnly)
					  && (marker.read(reinterpret_cast<char *>(&markerVersion),
									  qint64(sizeof(markerVersion)))
						  == qint64(sizeof(markerVersion)));
				marker.close();
			}
			const auto missingActiveVersionBeforeOpen
				= cacheOpened && closedClear && markerWritten
				  && (markerVersion >= 0)
				  && !QFileInfo(QDir(closedCachePath)
									.filePath(QString::number(markerVersion)))
						  .exists();
			if (guardedWeak.empty()) {
				nativeLifecycleResults->Report(caseName, false);
				continue;
			}
			Core::MacProtectedPath::ResetCachePathWalkCountForTesting();
			auto cacheInitializationTimer = QElapsedTimer();
			cacheInitializationTimer.start();
			auto mainThreadHeartbeatClock = QElapsedTimer();
			mainThreadHeartbeatClock.start();
			auto lastMainThreadHeartbeatNanoseconds
				= mainThreadHeartbeatClock.nsecsElapsed();
			auto maxMainThreadWorkNanoseconds = qint64(0);
			auto maxHeartbeatGapNanoseconds = qint64(0);
			auto maxHeartbeatGapWorkNanoseconds = qint64(-1);
			auto maxHeartbeatGapProcessWorkNanoseconds = qint64(-1);
			auto lastMainThreadHeartbeatAt = QDateTime::currentDateTime();
			auto lastMainThreadHeartbeatSteadyNanoseconds
				= std::chrono::duration_cast<std::chrono::nanoseconds>(
					  std::chrono::steady_clock::now().time_since_epoch())
					  .count();
			auto maxHeartbeatGapStartedAt = QDateTime();
			auto startupHeartbeatGaps = std::vector<MainThreadWorkInterval>();
			auto lastMainThreadCpuNanoseconds = MainThreadCpuTimeNanoseconds();
			auto mainThreadCpuClockAvailable
				= lastMainThreadCpuNanoseconds.has_value();
			auto lastProcessCpuNanoseconds = ProcessCpuTimeNanoseconds();
			auto processCpuClockAvailable
				= lastProcessCpuNanoseconds.has_value();
			const auto recordMainThreadHeartbeat = [&] {
				const auto now = mainThreadHeartbeatClock.nsecsElapsed();
				const auto wallGapNanoseconds
					= now - lastMainThreadHeartbeatNanoseconds;
				const auto currentMainThreadCpuNanoseconds
					= MainThreadCpuTimeNanoseconds();
				auto workNanoseconds = qint64(-1);
				if (currentMainThreadCpuNanoseconds
					&& lastMainThreadCpuNanoseconds) {
					workNanoseconds = std::max(
						qint64(0), *currentMainThreadCpuNanoseconds
									   - *lastMainThreadCpuNanoseconds);
					maxMainThreadWorkNanoseconds = std::max(
						maxMainThreadWorkNanoseconds, workNanoseconds);
				} else {
					mainThreadCpuClockAvailable = false;
				}
				const auto currentProcessCpuNanoseconds
					= ProcessCpuTimeNanoseconds();
				auto processWorkNanoseconds = qint64(-1);
				if (currentProcessCpuNanoseconds && lastProcessCpuNanoseconds) {
					processWorkNanoseconds
						= std::max(qint64(0), *currentProcessCpuNanoseconds
												  - *lastProcessCpuNanoseconds);
				} else {
					processCpuClockAvailable = false;
				}
				const auto currentMainThreadHeartbeatAt
					= QDateTime::currentDateTime();
				const auto currentMainThreadHeartbeatSteadyNanoseconds
					= std::chrono::duration_cast<std::chrono::nanoseconds>(
						  std::chrono::steady_clock::now().time_since_epoch())
						  .count();
				if (wallGapNanoseconds
					>= kStartupHeartbeatGapThresholdNanoseconds) {
					startupHeartbeatGaps.push_back({
						lastMainThreadHeartbeatAt,
						wallGapNanoseconds,
						workNanoseconds,
						processWorkNanoseconds,
						{},
						lastMainThreadHeartbeatSteadyNanoseconds,
						currentMainThreadCpuNanoseconds.value_or(-1),
					});
				}
				if (wallGapNanoseconds > maxHeartbeatGapNanoseconds) {
					maxHeartbeatGapNanoseconds = wallGapNanoseconds;
					maxHeartbeatGapWorkNanoseconds = workNanoseconds;
					maxHeartbeatGapProcessWorkNanoseconds
						= processWorkNanoseconds;
					maxHeartbeatGapStartedAt = lastMainThreadHeartbeatAt;
				}
				lastMainThreadHeartbeatNanoseconds = now;
				lastMainThreadHeartbeatAt = currentMainThreadHeartbeatAt;
				lastMainThreadHeartbeatSteadyNanoseconds
					= currentMainThreadHeartbeatSteadyNanoseconds;
				lastMainThreadCpuNanoseconds = currentMainThreadCpuNanoseconds;
				lastProcessCpuNanoseconds = currentProcessCpuNanoseconds;
			};
			auto mainThreadHeartbeat = QTimer();
			mainThreadHeartbeat.setInterval(10);
			mainThreadHeartbeat.setTimerType(Qt::PreciseTimer);
			QObject::connect(&mainThreadHeartbeat, &QTimer::timeout,
							 &mainThreadHeartbeat,
							 [&] { recordMainThreadHeartbeat(); });
			mainThreadHeartbeat.start();
			if (!guarded->createSession(
					RegressionUser(selfId, true, QString()),
					std::make_unique<Main::SessionSettings>())) {
				nativeLifecycleResults->Report(caseName, false);
				continue;
			}
			auto &data = guarded->session().data();
			const auto getAllowedCache = [&] {
				if (mediaCache) {
					return data.cacheBigFileIfAllowed();
				}
				return data.cacheIfAllowed();
			};
			const auto getCache = [&]() -> Storage::Cache::Database * {
				return mediaCache ? &data.cacheBigFile() : &data.cache();
			};
			constexpr auto kCacheUsableTimeoutMilliseconds = 10'000;
			constexpr auto kMaxCacheUsableNanoseconds
				= qint64(kCacheUsableTimeoutMilliseconds) * 1'000'000;
			const auto initializationPendingAtFirstAccess
				= !data.cacheInitializationFinishedForTesting(mediaCache);
			auto cacheInitializationNanoseconds = qint64(-1);
			auto cacheUsableNanoseconds = qint64(-1);
			auto cacheInitializationAllowed = false;
			const auto queuedKey = Storage::Cache::Key{
				0x4341434845515545ULL,
				mediaCache ? 0x4d45444941524541ULL : 0x4341434845524541ULL,
			};
			const auto queuedPayload
				= QByteArray("cache operation during startup");
			struct QueuedCacheOperations {
				FnMut<void(bool)> done;
				int completed = 0;
				bool passed = true;
			};
			const auto queuedOperations = AwaitCacheCallback<bool>(
				[&](auto done) {
					auto state = std::make_shared<QueuedCacheOperations>();
					state->done = std::move(done);
					const auto finish = [state](bool passed) {
						state->passed = state->passed && passed;
						if (++state->completed == 2) {
							state->done(state->passed);
							state->done = nullptr;
						}
					};
					getCache()->put(
						queuedKey, QByteArray(queuedPayload),
						[finish](Storage::Cache::Error error) mutable {
							finish(error.type
								   == Storage::Cache::Error::Type::None);
						});
					getCache()->get(queuedKey, [finish, queuedPayload](
												   QByteArray &&value) mutable {
						finish(value == queuedPayload);
					});
				},
				kCacheUsableTimeoutMilliseconds);
			const auto queuedOperationsPassed
				= queuedOperations && *queuedOperations;
			auto cacheUsableWithinBound = false;
			auto firstCache = static_cast<Storage::Cache::Database *>(nullptr);
			auto firstAccessNanoseconds = qint64(-1);
			auto firstAccessMainThreadWorkNanoseconds = qint64(-1);
			auto firstAccessStartedAtSteadyNanoseconds = qint64(-1);
			auto firstAccessInterval = MainThreadWorkInterval();
			auto firstAccessSchedulerTimeline
				= std::vector<Core::UiStallWatchdog::SchedulerSampleEvidence>();
			const auto startupScansCompleted = WaitForRegressionCondition([&] {
				if (Core::MacProtectedPath::CachePathWalkCountForTesting()
					!= 2) {
					return false;
				}
				if (!data.cacheInitializationFinishedForTesting(mediaCache)) {
					return false;
				}
				if (cacheInitializationNanoseconds < 0) {
					cacheInitializationNanoseconds
						= cacheInitializationTimer.nsecsElapsed();
				}
				cacheInitializationAllowed
					= data.cacheInitializationAllowedForTesting(mediaCache);
				if (!cacheInitializationAllowed) {
					return true;
				}
				const auto firstAccessStartedAt = QDateTime::currentDateTime();
				firstAccessStartedAtSteadyNanoseconds
					= std::chrono::duration_cast<std::chrono::nanoseconds>(
						  std::chrono::steady_clock::now().time_since_epoch())
						  .count();
				const auto firstAccessCpuBefore
					= MainThreadCpuTimeNanoseconds();
				auto timer = QElapsedTimer();
				timer.start();
				if (!getAllowedCache()) {
					return false;
				}
				firstCache = getCache();
				if (!firstCache) {
					return false;
				}
				firstAccessNanoseconds = timer.nsecsElapsed();
				const auto firstAccessCpuAfter = MainThreadCpuTimeNanoseconds();
				if (firstAccessCpuBefore && firstAccessCpuAfter) {
					firstAccessMainThreadWorkNanoseconds
						= std::max(qint64(0), *firstAccessCpuAfter
												  - *firstAccessCpuBefore);
				}
				firstAccessInterval = {
					firstAccessStartedAt,
					firstAccessNanoseconds,
					firstAccessMainThreadWorkNanoseconds,
					-1,
					u"first cache access"_q,
					firstAccessStartedAtSteadyNanoseconds,
					firstAccessCpuAfter.value_or(-1),
				};
				firstAccessSchedulerTimeline
					= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
				cacheUsableNanoseconds
					= cacheInitializationTimer.nsecsElapsed();
				cacheUsableWithinBound
					= cacheUsableNanoseconds < kMaxCacheUsableNanoseconds;
				return true;
			});
			mainThreadHeartbeat.stop();
			recordMainThreadHeartbeat();
			auto firstAccessSchedulerSamples = SchedulerTraceWindow();
			const auto firstAccessSchedulerCaptureRequired
				= firstAccessNanoseconds >= 50'000'000;
			if (firstAccessSchedulerCaptureRequired) {
				const auto firstAccessCaptureSettled = [&] {
					firstAccessSchedulerTimeline = Core::UiStallWatchdog::
						RecentSchedulerSamplesForTesting();
					firstAccessSchedulerSamples = SchedulerTraceForInterval(
						firstAccessInterval, firstAccessSchedulerTimeline);
					return !firstAccessSchedulerSamples.capturePending;
				};
				if (!firstAccessCaptureSettled()
					&& !WaitForRegressionCondition(firstAccessCaptureSettled,
												   1000)) {
					firstAccessSchedulerSamples
						= MarkSchedulerTraceCapturePending(
							std::move(firstAccessSchedulerSamples));
				}
			}
			const auto firstAccessEstimate = EstimateMainThreadWork(
				firstAccessMainThreadWorkNanoseconds, firstAccessNanoseconds,
				firstAccessSchedulerSamples);
			const auto firstAccessBudgetAssessment = AssessMainThreadWorkBudget(
				firstAccessEstimate, firstAccessMainThreadWorkNanoseconds,
				kMaxChatSwitchNanoseconds);
			const auto firstAccessWithinBudget = timingBudgetRun.Observe(
				firstAccessBudgetAssessment, firstAccessNanoseconds,
				kMaxChatSwitchNanoseconds,
				firstAccessStartedAtSteadyNanoseconds);
			const auto firstAccessRunnerNoiseEligible
				= MainThreadWorkBudgetIsUntracedWallOverrun(
					firstAccessBudgetAssessment, firstAccessNanoseconds,
					kMaxChatSwitchNanoseconds);
			if (firstAccessSchedulerCaptureRequired
				&& !firstAccessBudgetAssessment.schedulerEvidenceAvailable) {
				std::fprintf(
					stderr,
					"HARNESS ERROR: first-access scheduler trace unavailable: "
					"window_start_steady_ns=%lld wall_ns=%lld "
					"main_thread_cpu_ns=%lld budget_ns=%lld "
					"runner_noise_eligible=%d "
					"runner_noise_cpu_limit_ns=%lld.\n",
					static_cast<long long>(
						firstAccessStartedAtSteadyNanoseconds),
					static_cast<long long>(firstAccessNanoseconds),
					static_cast<long long>(
						firstAccessMainThreadWorkNanoseconds),
					static_cast<long long>(kMaxChatSwitchNanoseconds),
					firstAccessRunnerNoiseEligible,
					static_cast<long long>(
						kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds));
			}
			auto corroboratedStartupStalls
				= std::vector<CorroboratedStartupStall>();
			auto uncoveredStartupHeartbeatGaps = 0;
			auto lastMatchingEvidenceChange = QElapsedTimer();
			lastMatchingEvidenceChange.start();
			auto lastStartupEvidenceState = QString();
			const auto collectStartupWatchdogEvidence = [&] {
				const auto current = BuildCorroboratedStartupStalls(
					startupHeartbeatGaps,
					Core::UiStallWatchdog::RecentStallEvidenceForTesting());
				const auto acknowledgements = Core::UiStallWatchdog::
					RecentPingAcknowledgementsForTesting();
				const auto uncovered = CountUncoveredStartupHeartbeatGaps(
					startupHeartbeatGaps, current, acknowledgements);
				auto state = QString::number(uncovered);
				for (const auto &stall : current) {
					state += u":"_q + stall.evidence.startedAt;
				}
				if (state != lastStartupEvidenceState) {
					corroboratedStartupStalls = current;
					uncoveredStartupHeartbeatGaps = uncovered;
					lastStartupEvidenceState = std::move(state);
					lastMatchingEvidenceChange.restart();
				}
				return (uncoveredStartupHeartbeatGaps == 0)
					   && (lastMatchingEvidenceChange.elapsed() >= 50);
			};
			const auto startupWatchdogEvidenceSettled
				= !startupHeartbeatGaps.empty()
				  && WaitForRegressionCondition(collectStartupWatchdogEvidence,
												1000);
			if (!startupHeartbeatGaps.empty()
				&& !startupWatchdogEvidenceSettled) {
				std::fprintf(stderr, "Startup watchdog ping/ack coverage "
									 "or matching stall evidence did not "
									 "cover every QTimer heartbeat gap within "
									 "1000 ms.\n");
			}
			const auto startupSchedulerTraceSettled = [&] {
				const auto schedulerTimeline
					= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
				return std::all_of(
					begin(startupHeartbeatGaps), end(startupHeartbeatGaps),
					[&](const auto &gap) {
						return (gap.durationNanoseconds
								< kStartupHeartbeatGapThresholdNanoseconds)
							   || !SchedulerTraceForInterval(gap,
															 schedulerTimeline)
									   .capturePending;
					});
			};
			const auto startupSchedulerTraceCaptured
				= startupHeartbeatGaps.empty() || startupSchedulerTraceSettled()
				  || WaitForRegressionCondition(startupSchedulerTraceSettled,
												1000);
			if (!startupSchedulerTraceCaptured) {
				std::fprintf(
					stderr,
					"Startup scheduler history did not cover every heartbeat "
					"within 1000 ms; incomplete windows use fallback "
					"evidence.\n");
			}
			const auto startupStallEvidence
				= Core::UiStallWatchdog::RecentStallEvidenceForTesting();
			corroboratedStartupStalls = BuildCorroboratedStartupStalls(
				startupHeartbeatGaps, startupStallEvidence);
			const auto startupPingAcknowledgements
				= Core::UiStallWatchdog::RecentPingAcknowledgementsForTesting();
			const auto startupSchedulerTimeline
				= Core::UiStallWatchdog::RecentSchedulerSamplesForTesting();
			uncoveredStartupHeartbeatGaps = CountUncoveredStartupHeartbeatGaps(
				startupHeartbeatGaps, corroboratedStartupStalls,
				startupPingAcknowledgements);
			const auto startupHeartbeatGapCoverageProven
				= (uncoveredStartupHeartbeatGaps == 0);
			const auto startupStallSchedulerPreemptionProven
				= !corroboratedStartupStalls.empty() && processCpuClockAvailable
				  && AllCorroboratedStartupStallsHaveSchedulerProof(
					  corroboratedStartupStalls, processCpuClockAvailable);
			auto maxStartupStallIndex = std::optional<std::size_t>();
			auto maxStartupStallNanoseconds = qint64(0);
			for (auto i = 0U; i != corroboratedStartupStalls.size(); ++i) {
				if (corroboratedStartupStalls[i].interval.durationNanoseconds
					> maxStartupStallNanoseconds) {
					maxStartupStallNanoseconds
						= corroboratedStartupStalls[i]
							  .interval.durationNanoseconds;
					maxStartupStallIndex = i;
				}
			}
			auto startupStallStartedAt = QString(u"none"_q);
			auto startupStallHeartbeatGapStartedAt = QString(u"none"_q);
			auto startupStallMainThreadWorkNanoseconds = qint64(0);
			auto startupStallProcessWorkNanoseconds = qint64(0);
			auto startupStallSchedulerTrace = QString();
			auto startupStallStackCaptured = false;
			auto startupStallEvidenceMatched = false;
			if (maxStartupStallIndex) {
				const auto &stall
					= corroboratedStartupStalls[*maxStartupStallIndex];
				startupStallStartedAt = stall.evidence.startedAt;
				startupStallHeartbeatGapStartedAt
					= stall.heartbeatGapStartedAt.toString(Qt::ISODateWithMs);
				startupStallMainThreadWorkNanoseconds
					= stall.interval.mainThreadWorkNanoseconds;
				startupStallProcessWorkNanoseconds
					= stall.interval.processWorkNanoseconds;
				startupStallSchedulerTrace = stall.evidence.schedulerTrace;
				startupStallStackCaptured
					= !stall.evidence.stack.isEmpty()
					  && (stall.evidence.stack != u"stack unavailable"_q);
				startupStallEvidenceMatched = true;
			}
			const auto startupStallSchedulerSamples
				= int(startupStallSchedulerTrace.size());
			const auto startupStallSchedulerRunning
				= int(startupStallSchedulerTrace.count(u'R'));
			const auto startupStallSchedulerWaiting
				= int(startupStallSchedulerTrace.count(u'W'));
			const auto startupStallSchedulerUninterruptible
				= int(startupStallSchedulerTrace.count(u'U'));
			const auto startupStallSchedulerOther
				= startupStallSchedulerSamples - startupStallSchedulerRunning
				  - startupStallSchedulerWaiting
				  - startupStallSchedulerUninterruptible;
			auto maxStartupEstimatedWorkNanoseconds
				= maxMainThreadWorkNanoseconds;
			auto startupWorkWithinBound = true;
			for (const auto &gap : startupHeartbeatGaps) {
				const auto startupWork = EstimateStartupWork(
					gap, startupPingAcknowledgements, startupStallEvidence,
					startupSchedulerTimeline);
				const auto &schedulerSamples = startupWork.schedulerSamples;
				const auto &trace = schedulerSamples.trace;
				const auto &estimate = startupWork.estimate;
				const auto budgetAssessment = AssessMainThreadWorkBudget(
					estimate, gap.mainThreadWorkNanoseconds, 100'000'000);
				const auto withinBudget = timingBudgetRun.Observe(
					budgetAssessment, gap.durationNanoseconds, 100'000'000,
					gap.startedAtSteadyNanoseconds);
				const auto runnerNoiseEligible
					= MainThreadWorkBudgetIsUntracedWallOverrun(
						budgetAssessment, gap.durationNanoseconds, 100'000'000);
				const auto withinBudgetWithNoiseAllowance
					= withinBudget || runnerNoiseEligible;
				maxStartupEstimatedWorkNanoseconds
					= std::max(maxStartupEstimatedWorkNanoseconds,
							   budgetAssessment.workNanoseconds);
				startupWorkWithinBound
					= startupWorkWithinBound && withinBudgetWithNoiseAllowance;
				const auto schedulerCaptureRequired
					= gap.durationNanoseconds >= 100'000'000;
				if (schedulerCaptureRequired
					&& !budgetAssessment.schedulerEvidenceAvailable) {
					std::fprintf(
						stderr,
						"HARNESS ERROR: startup scheduler trace unavailable: "
						"started_at=%s window_start_steady_ns=%lld "
						"wall_ns=%lld main_thread_cpu_ns=%lld "
						"budget_ns=100000000 runner_noise_eligible=%d "
						"runner_noise_cpu_limit_ns=%lld.\n",
						gap.startedAt.toString(Qt::ISODateWithMs)
							.toUtf8()
							.constData(),
						static_cast<long long>(gap.startedAtSteadyNanoseconds),
						static_cast<long long>(gap.durationNanoseconds),
						static_cast<long long>(gap.mainThreadWorkNanoseconds),
						runnerNoiseEligible,
						static_cast<long long>(
							kMaxUntracedRunnerNoiseMainThreadCpuNanoseconds));
				}
				const auto gapStartedAtUtf8
					= gap.startedAt.toString(Qt::ISODateWithMs).toUtf8();
				const auto traceLatin1
					= trace.isEmpty() ? QByteArray("none") : trace.toLatin1();
				std::fprintf(
					stderr,
					"Cache startup work window: started_at=%s "
					"wall_ns=%lld "
					"main_thread_cpu_ns=%lld "
					"blocked_estimate_ns=%lld "
					"estimated_work_ns=%lld budget_ns=100000000 "
					"capture_pending=%d trace_samples=%zu trace=%s "
					"within_budget=%d cpu_only_within_budget=%d "
					"scheduler_capture_required=%d "
					"scheduler_evidence_available=%d.\n",
					gapStartedAtUtf8.constData(),
					static_cast<long long>(gap.durationNanoseconds),
					static_cast<long long>(gap.mainThreadWorkNanoseconds),
					static_cast<long long>(estimate.blockedNanoseconds),
					static_cast<long long>(budgetAssessment.workNanoseconds),
					schedulerSamples.capturePending,
					static_cast<std::size_t>(trace.size()),
					traceLatin1.constData(), withinBudget,
					MainThreadCpuWorkWithinBudget(gap.mainThreadWorkNanoseconds,
												  100'000'000),
					schedulerCaptureRequired,
					budgetAssessment.schedulerEvidenceAvailable);
			}
			const auto startupWithinBound
				= mainThreadCpuClockAvailable
				  && MainThreadCpuWorkWithinBudget(maxMainThreadWorkNanoseconds,
												   100'000'000)
				  && startupWorkWithinBound;
			for (const auto &stall : corroboratedStartupStalls) {
				const auto startedAtUtf8 = stall.evidence.startedAt.toUtf8();
				const auto heartbeatGapStartedAtUtf8
					= stall.heartbeatGapStartedAt.toString(Qt::ISODateWithMs)
						  .toUtf8();
				const auto schedulerTraceLatin1
					= stall.evidence.schedulerTrace.toLatin1();
				const auto stackUtf8 = stall.evidence.stack.toUtf8();
				const auto stackCaptured
					= !stall.evidence.stack.isEmpty()
					  && (stall.evidence.stack != u"stack unavailable"_q);
				std::fprintf(
					stderr,
					"Cache startup watchdog stall: cache=%s "
					"started_at=%s "
					"duration_ms=%lld heartbeat_gap_started_at=%s "
					"scheduler_trace=%s stack_captured=%d stack=%s\n",
					mediaCache ? "media_cache" : "cache",
					startedAtUtf8.constData(),
					static_cast<long long>(stall.evidence.durationMilliseconds),
					heartbeatGapStartedAtUtf8.constData(),
					schedulerTraceLatin1.constData(), stackCaptured,
					stackUtf8.constData());
			}
			const auto first = (firstCache != nullptr);
			const auto second
				= (getAllowedCache() != nullptr) && (getCache() != nullptr);
			auto chatSwitch = CacheChatSwitchRegressionResult();
			auto dialogsHandler = FirstDialogsHandlerRegressionResult();
			if (first && !mediaCache) {
				dialogsHandler = RunFirstDialogsHandlerLatencyRegression(
					guarded, timingBudgetRun);
				std::fprintf(
					stderr,
					"First messages.getDialogs handler latency "
					"regression: "
					"seeded_directories=125 seeded_files=169 "
					"requests=%d "
					"parsed=%d chats=%d dialogs=%d messages=%d "
					"documents=%d "
					"cache_walks=%d max_handler_ns=%lld "
					"main_thread_cpu_ns=%lld blocked_estimate_ns=%lld "
					"estimated_work_ns=%lld trace=%s "
					"within_budget=%d cpu_only_within_budget=%d "
					"runner_noise_eligible=%d under_50ms=%d.\n",
					dialogsHandler.requests, dialogsHandler.responseParsed,
					dialogsHandler.processedChats,
					dialogsHandler.processedDialogs,
					dialogsHandler.processedMessages,
					dialogsHandler.processedDocuments,
					dialogsHandler.cacheWalks,
					static_cast<long long>(dialogsHandler.handlerNanoseconds),
					static_cast<long long>(
						dialogsHandler.handlerMainThreadCpuNanoseconds),
					static_cast<long long>(
						dialogsHandler.handlerBlockedEstimateNanoseconds),
					static_cast<long long>(
						dialogsHandler.handlerEstimatedWorkNanoseconds),
					(dialogsHandler.handlerSchedulerTrace.isEmpty()
						 ? "none"
						 : dialogsHandler.handlerSchedulerTrace.toLatin1()
							   .constData()),
					dialogsHandler.handlerWithinBudget,
					dialogsHandler.handlerCpuOnlyWithinBudget,
					dialogsHandler.handlerRunnerNoiseEligible,
					dialogsHandler.handlerNanoseconds < kMaxHandlerNanoseconds);
				auto &app = Core::App();
				const auto window = app.ensureSeparateWindowFor(guarded);
				const auto closeWindow = gsl::finally([&] {
					if (window && app.separateWindowFor(guarded) == window) {
						app.closeWindow(window);
					}
				});
				chatSwitch = RunCacheChatSwitchLatencyRegression(
					guarded, window, timingBudgetRun);
				const auto initialHistorySelectionTraceLatin1
					= chatSwitch.initialHistorySelectionSchedulerTrace.isEmpty()
						  ? QByteArray("none")
						  : chatSwitch.initialHistorySelectionSchedulerTrace
								.toLatin1();
				std::fprintf(
					stderr,
					"Initial history selection: peer_id=%lld "
					"wall_ns=%lld main_thread_work_ns=%lld "
					"blocked_estimate_ns=%lld "
					"estimated_work_ns=%lld "
					"budget_ns=%lld trace=%s "
					"within_budget=%d cpu_only_within_budget=%d "
					"scheduler_preemption_proven=%d.\n",
					static_cast<long long>(
						chatSwitch.initialHistorySelectionPeerId),
					static_cast<long long>(
						chatSwitch.initialHistorySelectionNanoseconds),
					static_cast<long long>(
						chatSwitch
							.initialHistorySelectionMainThreadWorkNanoseconds),
					static_cast<long long>(
						chatSwitch.initialHistorySelectionBlockedNanoseconds),
					static_cast<long long>(
						chatSwitch
							.initialHistorySelectionEstimatedWorkNanoseconds),
					static_cast<long long>(kMaxChatSwitchNanoseconds),
					initialHistorySelectionTraceLatin1.constData(),
					chatSwitch.initialHistorySelectionWithinBudget,
					MainThreadCpuWorkWithinBudget(
						chatSwitch
							.initialHistorySelectionMainThreadWorkNanoseconds,
						kMaxChatSwitchNanoseconds),
					chatSwitch
						.initialHistorySelectionSchedulerPreemptionProven);
				std::fprintf(
					stderr,
					"History chat mode invalidation: "
					"wide_before=%d "
					"window_maximized_before=%d window_width_for_wide=%d "
					"history_width_for_wide=%d wide_threshold=%d "
					"changed_while_hidden=%d "
					"full_resize_before=%d "
					"full_resize_after=%d layout_wide_after=%d "
					"transitions_settled=%d rebuilt=%d.\n",
					chatSwitch.historyChatModeInitiallyWide,
					chatSwitch.historyChatModeWindowWasMaximized,
					chatSwitch.historyChatModeWindowWidthForWide,
					chatSwitch.historyChatModeHistoryWidthForWide,
					st::adaptiveChatWideWidth,
					chatSwitch.historyChatModeChangedWhileHidden,
					chatSwitch.historyChatModeResizeCountBefore,
					chatSwitch.historyChatModeResizeCountAfter,
					chatSwitch.historyChatModeLayoutWideAfter,
					chatSwitch.chatSwitchTransitionsSettled,
					chatSwitch.historyChatModeInvalidationRebuilt);
				std::fprintf(
					stderr,
					"Cache chat switch latency regression: "
					"seeded_directories=125 seeded_files=169 "
					"reactions=%d "
					"hydrated_documents=%d chat_switches=%d "
					"attach_menu_bot_count=%d "
					"minimized_restore=%d "
					"initial_history_window_activated=%d "
					"all_chat_switch_windows_activated=%d "
					"minimized_switch_ns=%lld "
					"minimized_restore_budget_ns=%lld "
					"max_hydration_ns=%lld "
					"max_hydration_work_ns=%lld "
					"hydration_scheduler_preemption_proven=%d "
					"max_switch_ns=%lld "
					"max_switch_work_ns=%lld "
					"max_recurring_switch_work_ns=%lld "
					"max_switch_estimated_work_ns=%lld "
					"max_recurring_switch_estimated_work_ns=%"
					"lld "
					"max_switch_index=%d "
					"max_switch_peer_id=%lld "
					"switch_scheduler_preemption_proven=%d "
					"attach_menu_first_hover_ns=%lld "
					"attach_menu_hover_ns=%lld "
					"attach_menu_update_hover_ns=%lld "
					"attach_menu_uncached_peer_ns=%lld "
					"attach_menu_first_hover_callback_cpu_ns=%"
					"lld "
					"attach_menu_update_hover_callback_cpu_ns=%"
					"lld "
					"attach_menu_uncached_peer_callback_cpu_ns="
					"%lld "
					"attach_menu_first_hover_callback_wall_ns=%"
					"lld "
					"attach_menu_update_hover_callback_wall_ns="
					"%lld "
					"attach_menu_uncached_peer_callback_wall_"
					"ns=%lld "
					"attach_menu_scheduler_preemption_proven=%"
					"d "
					"attach_menu_cached=%d "
					"attach_menu_invalidated=%d "
					"attach_menu_build_deferred=%d "
					"attach_menu_uncached_ready=%d "
					"attach_menu_uncached_deferred_failures=%d "
					"attach_menu_uncached_missing_bot_failures="
					"%d "
					"attach_menu_uncached_build_count_failures="
					"%d "
					"attach_menu_cache_bound=%d "
					"pending_reveal_after_controls_geometry=%d "
					"chat_switch_compose_ui_reused=%d "
					"field_autocomplete_suggestions_ready=%d "
					"menu_commands_unfocused=%d "
					"bot_commands_unfocused=%d "
					"history_chat_mode_invalidation_rebuilt=%d "
					"dialog_histories_ready=%d "
					"synthetic_histories_ready=%d "
					"max_stall_ns=%lld within_budgets=%d.\n",
					chatSwitch.reactions, chatSwitch.hydratedDocuments,
					chatSwitch.chatSwitches, chatSwitch.attachMenuBotCount,
					chatSwitch.minimizedRestore,
					chatSwitch.initialHistoryWindowActivated,
					chatSwitch.chatSwitchWindowsActivated,
					static_cast<long long>(
						chatSwitch.minimizedSwitchNanoseconds),
					static_cast<long long>(kMaxMinimizedRestoreNanoseconds),
					static_cast<long long>(chatSwitch.maxHydrationNanoseconds),
					static_cast<long long>(
						chatSwitch.maxHydrationMainThreadWorkNanoseconds),
					chatSwitch.hydrationSchedulerPreemptionProven,
					static_cast<long long>(chatSwitch.maxChatSwitchNanoseconds),
					static_cast<long long>(
						chatSwitch.maxChatSwitchMainThreadWorkNanoseconds),
					static_cast<long long>(
						chatSwitch
							.maxRecurringChatSwitchMainThreadWorkNanoseconds),
					static_cast<long long>(
						chatSwitch.maxChatSwitchEstimatedWorkNanoseconds),
					static_cast<long long>(
						chatSwitch
							.maxRecurringChatSwitchEstimatedWorkNanoseconds),
					chatSwitch.maxChatSwitchIndex,
					static_cast<long long>(chatSwitch.maxChatSwitchPeerId),
					chatSwitch.chatSwitchSchedulerPreemptionProven,
					static_cast<long long>(
						chatSwitch.attachMenuFirstHoverNanoseconds),
					static_cast<long long>(
						chatSwitch.attachMenuHoverNanoseconds),
					static_cast<long long>(
						chatSwitch.attachMenuInvalidationHoverNanoseconds),
					static_cast<long long>(
						chatSwitch.attachMenuUncachedPeerNanoseconds),
					static_cast<long long>(
						chatSwitch.attachMenuFirstHoverCallbackCpuNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuInvalidationCallbackCpuNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuUncachedPeerCallbackCpuNanoseconds),
					static_cast<long long>(
						chatSwitch.attachMenuFirstHoverCallbackWallNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuInvalidationCallbackWallNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuUncachedPeerCallbackWallNanoseconds),
					chatSwitch.attachMenuSchedulerPreemptionProven,
					chatSwitch.attachMenuCacheReused,
					chatSwitch.attachMenuInvalidationRebuilt,
					chatSwitch.attachMenuBuildDeferredUntilHover,
					chatSwitch.attachMenuUncachedPeersReady,
					chatSwitch.attachMenuUncachedDeferredFailures,
					chatSwitch.attachMenuUncachedMissingBotFailures,
					chatSwitch.attachMenuUncachedBuildCountFailures,
					chatSwitch.attachMenuCacheBounded,
					chatSwitch.pendingRevealStartedAfterControlsGeometry,
					chatSwitch.chatSwitchComposeUiReused,
					chatSwitch.fieldAutocompleteSuggestionsReady,
					chatSwitch.menuCommandsShownWhileFieldUnfocused,
					chatSwitch.botCommandsShownWhileFieldUnfocused,
					chatSwitch.historyChatModeInvalidationRebuilt,
					chatSwitch.dialogHistoriesReady,
					chatSwitch.syntheticHistoriesReady,
					static_cast<long long>(chatSwitch.maxStallNanoseconds),
					chatSwitch.passed);
				std::fprintf(
					stderr,
					"Attach-menu callback work: "
					"cached_hover_wall_ns=%lld "
					"cached_hover_estimated_work_ns=%lld "
					"first_hover_estimated_work_ns=%lld "
					"invalidation_estimated_work_ns=%lld "
					"uncached_peer_estimated_work_ns=%lld "
					"budget_ns=%lld.\n",
					static_cast<long long>(
						chatSwitch.attachMenuHoverCallbackWallNanoseconds),
					static_cast<long long>(
						chatSwitch.attachMenuHoverEstimatedWorkNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuFirstHoverEstimatedWorkNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuInvalidationEstimatedWorkNanoseconds),
					static_cast<long long>(
						chatSwitch
							.attachMenuUncachedPeerEstimatedWorkNanoseconds),
					static_cast<long long>(kMaxChatSwitchNanoseconds));
				if (!chatSwitch.chatSwitchSchedulerPreemptionProven
					|| !chatSwitch.hydrationSchedulerPreemptionProven
					|| !chatSwitch.attachMenuSchedulerPreemptionProven) {
					const auto callbackNames
						= chatSwitch.schedulerEvidenceCallbackNamesWithoutProof;
					const auto callbackNamesUtf8
						= (callbackNames.isEmpty() ? QString(u"none"_q)
												   : callbackNames)
							  .toUtf8();
					std::fprintf(
						stderr,
						"Cache scheduler evidence diagnostics: "
						"skipped_records=%d unmatched_callbacks=%d "
						"callbacks_without_proof=%d "
						"callback_names_without_proof=%s.\n",
						chatSwitch.schedulerEvidenceSkippedRecords,
						chatSwitch.schedulerEvidenceUnmatchedCallbacks,
						chatSwitch.schedulerEvidenceCallbacksWithoutProof,
						callbackNamesUtf8.constData());
				}
			}
			auto swappedRootRefused = false;
			auto directFallbackClosed = false;
			auto rootRestoreSucceeded = true;
			const auto cachePath = mediaCache
									   ? guarded->local().cacheBigFilePath()
									   : guarded->local().cachePath();
			const auto movedCachePath
				= cachePath + ".cache-access-identity-backup";
			if (first) {
				auto rootMoved = false;
				auto protectedSymlinkCreated = false;
				const auto restoreCachePath = gsl::finally([&] {
					if (protectedSymlinkCreated && !QFile::remove(cachePath)) {
						rootRestoreSucceeded = false;
					}
					if (rootMoved
						&& !QDir().rename(movedCachePath, cachePath)) {
						rootRestoreSucceeded = false;
					}
				});
				if (!QFileInfo::exists(movedCachePath)) {
					rootMoved = QDir().rename(cachePath, movedCachePath);
				}
				if (rootMoved) {
					protectedSymlinkCreated
						= QFile::link(fixtures.cacheRoot, cachePath);
				}
				if (rootMoved && protectedSymlinkCreated) {
					swappedRootRefused = (getAllowedCache() == nullptr);
					const auto fallback = getCache();
					const auto directWrite
						= AwaitCacheCallback<Storage::Cache::Error>(
							[&](auto done) {
								fallback->put(
									Storage::Cache::Key{0xCA5E,
														uint64(mediaCache)},
									QByteArray("refused"), std::move(done));
							});
					directFallbackClosed
						= directWrite
						  && (directWrite->type
							  == Storage::Cache::Error::Type::IO);
				}
			}
			const auto startupWalks
				= Core::MacProtectedPath::CachePathWalkCountForTesting();
			const auto mainThreadWalks = Core::MacProtectedPath::
				CachePathWalkMainThreadCountForTesting();
			const auto heartbeatGapStartedAtUtf8
				= (maxHeartbeatGapStartedAt.isValid()
					   ? maxHeartbeatGapStartedAt.toString(Qt::ISODateWithMs)
					   : QString(u"none"_q))
					  .toUtf8();
			const auto startupStallStartedAtUtf8
				= startupStallStartedAt.toUtf8();
			const auto startupStallHeartbeatGapStartedAtUtf8
				= startupStallHeartbeatGapStartedAt.toUtf8();
			const auto startupStallSchedulerTraceLatin1
				= startupStallSchedulerTrace.isEmpty()
					  ? QByteArray("none")
					  : startupStallSchedulerTrace.toLatin1();
			const auto firstAccessSchedulerTraceLatin1
				= firstAccessSchedulerSamples.trace.isEmpty()
					  ? QByteArray("none")
					  : firstAccessSchedulerSamples.trace.toLatin1();
			std::fprintf(
				stderr,
				"Cache access latency regression: cache=%s "
				"seeded_directories=125 seeded_files=169 "
				"closed_clear_missing_active=%d "
				"cache_initialization_ns=%lld "
				"initialization_allowed=%d "
				"queued_ops_before_ready=%d queued_ops_passed=%d "
				"cache_usable_ns=%lld under_10s=%d "
				"max_main_thread_work_ns=%lld "
				"max_startup_estimated_work_ns=%lld "
				"max_heartbeat_gap_ns=%lld "
				"max_heartbeat_gap_work_ns=%lld "
				"heartbeat_gap_process_work_ns=%lld "
				"heartbeat_gap_started_at=%s "
				"startup_heartbeat_gap_count=%d "
				"startup_uncovered_heartbeat_gaps=%d "
				"startup_heartbeat_gap_coverage_proven=%d "
				"startup_stall_count=%d "
				"max_startup_stall_ns=%lld "
				"startup_stall_main_thread_work_ns=%lld "
				"startup_stall_process_work_ns=%lld "
				"startup_stall_started_at=%s "
				"startup_stall_heartbeat_gap_started_at=%s "
				"startup_stall_scheduler_samples=%d "
				"startup_stall_scheduler_running=%d "
				"startup_stall_scheduler_waiting=%d "
				"startup_stall_scheduler_uninterruptible=%d "
				"startup_stall_scheduler_other=%d "
				"startup_stall_scheduler_trace=%s "
				"startup_stall_stack_captured=%d "
				"startup_stall_evidence_matched=%d "
				"startup_stall_scheduler_preemption_proven=%d "
				"startup_within_budget=%d "
				"first_access_ns=%lld "
				"first_access_main_thread_cpu_ns=%lld "
				"first_access_blocked_estimate_ns=%lld "
				"first_access_estimated_work_ns=%lld "
				"first_access_trace=%s "
				"first_access_within_budget=%d "
				"first_access_cpu_only_within_budget=%d under_50ms=%d "
				"root_swap_refused=%d direct_fallback_closed=%d "
				"root_restored=%d startup_walks=%d "
				"main_thread_walks=%d.\n",
				mediaCache ? "media_cache" : "cache",
				missingActiveVersionBeforeOpen,
				static_cast<long long>(cacheInitializationNanoseconds),
				cacheInitializationAllowed, initializationPendingAtFirstAccess,
				queuedOperationsPassed,
				static_cast<long long>(cacheUsableNanoseconds),
				cacheUsableWithinBound,
				static_cast<long long>(maxMainThreadWorkNanoseconds),
				static_cast<long long>(maxStartupEstimatedWorkNanoseconds),
				static_cast<long long>(maxHeartbeatGapNanoseconds),
				static_cast<long long>(maxHeartbeatGapWorkNanoseconds),
				static_cast<long long>(maxHeartbeatGapProcessWorkNanoseconds),
				heartbeatGapStartedAtUtf8.constData(),
				int(startupHeartbeatGaps.size()), uncoveredStartupHeartbeatGaps,
				startupHeartbeatGapCoverageProven,
				int(corroboratedStartupStalls.size()),
				static_cast<long long>(maxStartupStallNanoseconds),
				static_cast<long long>(startupStallMainThreadWorkNanoseconds),
				static_cast<long long>(startupStallProcessWorkNanoseconds),
				startupStallStartedAtUtf8.constData(),
				startupStallHeartbeatGapStartedAtUtf8.constData(),
				startupStallSchedulerSamples, startupStallSchedulerRunning,
				startupStallSchedulerWaiting,
				startupStallSchedulerUninterruptible,
				startupStallSchedulerOther,
				startupStallSchedulerTraceLatin1.constData(),
				startupStallStackCaptured, startupStallEvidenceMatched,
				startupStallSchedulerPreemptionProven, startupWithinBound,
				static_cast<long long>(firstAccessNanoseconds),
				static_cast<long long>(firstAccessMainThreadWorkNanoseconds),
				static_cast<long long>(firstAccessEstimate.blockedNanoseconds),
				static_cast<long long>(
					firstAccessBudgetAssessment.workNanoseconds),
				firstAccessSchedulerTraceLatin1.constData(),
				firstAccessWithinBudget,
				MainThreadCpuWorkWithinBudget(
					firstAccessMainThreadWorkNanoseconds,
					kMaxChatSwitchNanoseconds),
				firstAccessNanoseconds < kMaxChatSwitchNanoseconds,
				swappedRootRefused, directFallbackClosed, rootRestoreSucceeded,
				startupWalks, mainThreadWalks);
			const auto passed
				= startupScansCompleted && first && second
				  && missingActiveVersionBeforeOpen
				  && initializationPendingAtFirstAccess
				  && queuedOperationsPassed && cacheInitializationAllowed
				  && cacheUsableWithinBound && (startupWalks == 2)
				  && (mainThreadWalks == 0) && swappedRootRefused
				  && directFallbackClosed && rootRestoreSucceeded
				  && startupWithinBound && (mediaCache || chatSwitch.passed)
				  && (mediaCache || dialogsHandler.passed)
				  && timingBudgetRun.WithinBudget();
			nativeLifecycleResults->Report(caseName,
										   passed && accountCleanup.cleanup());
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName = mediaCache ? "failed-init-media-cache-access"
											 : "failed-init-cache-access";
			nativeLifecycleResults->StartCase(caseName);
			const auto passed = RunFailedCacheInitializationAccessRegression(
				domain, selfId, fixtures, mediaCache);
			nativeLifecycleResults->Report(caseName, passed);
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName = mediaCache
									  ? "media-cache-stats-initialization"
									  : "cache-stats-initialization";
			nativeLifecycleResults->StartCase(caseName);
			const auto passed = RunCacheStatisticsInitializationRegression(
				domain, selfId, mediaCache);
			nativeLifecycleResults->Report(caseName, passed);
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName
				= mediaCache ? "post-open-media-cache" : "post-open-cache";
			nativeLifecycleResults->StartCase(caseName);
			const auto guarded = domain.add(MTP::Environment::Production);
			auto accountCleanup
				= RegressionAccountCleanup(domain, guarded, accountFallback);
			guarded->mtp().stopForServerEnrollment();
			guarded->setSessionUserId(selfId);
			const auto cachePath = mediaCache
									   ? guarded->local().cacheBigFilePath()
									   : guarded->local().cachePath();
			auto opened = Storage::Cache::Database(
				cachePath, mediaCache ? guarded->local().cacheBigFileSettings()
									  : guarded->local().cacheSettings());
			const auto preopened = OpenCache(opened, guarded, mediaCache);
			const auto closed
				= preopened ? AwaitCacheCallback<int>([&](auto done) {
					  opened.close(
						  [done = std::move(done)]() mutable { done(1); });
				  })
							: std::optional<int>();
			opened.sync();
			if (!preopened || !closed || (*closed != 1)
				|| !guarded->createSession(
					RegressionUser(selfId, true, QString()),
					std::make_unique<Main::SessionSettings>())) {
				nativeLifecycleResults->Report(caseName, false);
				continue;
			}
			auto &data = guarded->session().data();
			const auto cacheReady = WaitForRegressionCondition([&] {
				const auto cache = mediaCache ? data.cacheBigFileIfAllowed()
											  : data.cacheIfAllowed();
				return cache != nullptr;
			});
			const auto cache = [&]() -> Storage::Cache::Database & {
				return mediaCache ? data.cacheBigFile() : data.cache();
			};
			const auto clearCaches = [guarded] {
				auto &sessionData = guarded->session().data();
				sessionData.clearLocalStorage();
				sessionData.cache().sync();
				sessionData.cacheBigFile().sync();
			};
			const auto passed = cacheReady
								&& RunPostOpenCacheSymlinkRegression(
									cachePath,
									mediaCache ? fixtures.openedMediaCache
											   : fixtures.openedCache,
									cache, clearCaches, [guarded, mediaCache] {
										return RunRefusedCacheReaderRegressions(
											guarded, mediaCache);
									});
			nativeLifecycleResults->Report(caseName,
										   passed && accountCleanup.cleanup());
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName
				= mediaCache ? "post-clear-media-cache" : "post-clear-cache";
			nativeLifecycleResults->StartCase(caseName);
			const auto guarded = domain.add(MTP::Environment::Production);
			auto accountCleanup
				= RegressionAccountCleanup(domain, guarded, accountFallback);
			guarded->mtp().stopForServerEnrollment();
			guarded->setSessionUserId(selfId);
			const auto cachePath = mediaCache
									   ? guarded->local().cacheBigFilePath()
									   : guarded->local().cachePath();
			if (!guarded->createSession(
					RegressionUser(selfId, true, QString()),
					std::make_unique<Main::SessionSettings>())) {
				nativeLifecycleResults->Report(caseName, false);
				continue;
			}
			auto &data = guarded->session().data();
			const auto cacheIfAllowed = [&] {
				return mediaCache ? data.cacheBigFileIfAllowed()
								  : data.cacheIfAllowed();
			};
			const auto cacheReady = WaitForRegressionCondition([&] {
				return data.cacheInitializationFinishedForTesting(mediaCache)
					   && (cacheIfAllowed() != nullptr);
			});
			const auto passed = cacheReady
								&& RunClearThenCacheSymlinkRegression(
									guarded, mediaCache, cachePath,
									mediaCache ? fixtures.openedMediaCache
											   : fixtures.openedCache,
									mediaCache ? fixtures.openedCache
											   : fixtures.openedMediaCache,
									[guarded, mediaCache] {
										return RunRefusedCacheReaderRegressions(
											guarded, !mediaCache);
									});
			nativeLifecycleResults->Report(caseName,
										   passed && accountCleanup.cleanup());
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName = mediaCache
									  ? "clear-marker-rewrite-media-cache"
									  : "clear-marker-rewrite-cache";
			nativeLifecycleResults->StartCase(caseName);
			const auto passed = RunCacheVersionMarkerRewriteRegression(
				domain, selfId, accountFallback, mediaCache);
			nativeLifecycleResults->Report(caseName, passed);
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName
				= mediaCache ? "pending-media-cache-clear-session-destruction"
							 : "pending-cache-clear-session-destruction";
			nativeLifecycleResults->StartCase(caseName);
			const auto passed
				= RunPendingCacheClearSessionDestructionRegression(
					domain, selfId, mediaCache);
			nativeLifecycleResults->Report(caseName, passed);
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName
				= mediaCache ? "logout-before-media-cache-initialization"
							 : "logout-before-cache-initialization";
			nativeLifecycleResults->StartCase(caseName);
			const auto passed = RunLogoutBeforeCacheInitializationRegression(
				domain, selfId, mediaCache);
			nativeLifecycleResults->Report(caseName, passed);
		}
		for (const auto mediaCache : {false, true}) {
			const auto caseName = mediaCache ? "cold-post-open-media-cache"
											 : "cold-post-open-cache";
			nativeLifecycleResults->StartCase(caseName);
			const auto guarded = domain.add(MTP::Environment::Production);
			auto accountCleanup
				= RegressionAccountCleanup(domain, guarded, accountFallback);
			guarded->mtp().stopForServerEnrollment();
			guarded->setSessionUserId(selfId);
			const auto cachePath = mediaCache
									   ? guarded->local().cacheBigFilePath()
									   : guarded->local().cachePath();
			const auto versionPath = QDir(cachePath).filePath("version");
			const auto cacheSettings
				= mediaCache ? guarded->local().cacheBigFileSettings()
							 : guarded->local().cacheSettings();
			auto existing = Storage::Cache::Database(cachePath, cacheSettings);
			auto cacheKey = mediaCache ? guarded->local().cacheBigFileKey()
									   : guarded->local().cacheKey();
			const auto opened = CacheOperationSucceeded(
				AwaitCacheCallback<Storage::Cache::Error>([&](auto done) {
					existing.open(std::move(cacheKey), std::move(done));
				}));
			const auto seed
				= opened
					  ? AwaitCacheCallback<Storage::Cache::Error>(
							[&](auto done) {
								existing.put(
									Storage::Cache::Key{0x4e4f4d41524b4552ULL,
														uint64(mediaCache)},
									QByteArray("version marker omitted"),
									std::move(done));
							})
					  : std::optional<Storage::Cache::Error>();
			const auto existingClosed = AwaitCacheCallback<int>([&](auto done) {
				existing.close([done = std::move(done)]() mutable { done(1); });
			});
			existing.sync();
			const auto markerWasRemoved
				= !QFileInfo::exists(versionPath) || QFile::remove(versionPath);
			const auto coldBeforeOpen
				= markerWasRemoved && !QFileInfo::exists(versionPath)
				  && QFileInfo(QDir(cachePath).filePath("0/binlog")).isFile();
			if (!guarded->createSession(
					RegressionUser(selfId, true, QString()),
					std::make_unique<Main::SessionSettings>())) {
				nativeLifecycleResults->Report(caseName, false);
				continue;
			}
			auto &data = guarded->session().data();
			const auto cacheReady = WaitForRegressionCondition([&] {
				const auto cache = mediaCache ? data.cacheBigFileIfAllowed()
											  : data.cacheIfAllowed();
				return cache != nullptr;
			});
			const auto cache = [&]() -> Storage::Cache::Database & {
				return mediaCache ? data.cacheBigFile() : data.cache();
			};
			const auto clearCaches = [guarded] {
				auto &sessionData = guarded->session().data();
				sessionData.clearLocalStorage();
				sessionData.cache().sync();
				sessionData.cacheBigFile().sync();
			};
			const auto activeVersion = ActiveCacheVersionPath(cachePath);
			const auto markerMissingAfterOpen = !QFileInfo::exists(versionPath);
			const auto passed
				= opened && CacheOperationSucceeded(seed) && existingClosed
				  && (*existingClosed == 1) && coldBeforeOpen && cacheReady
				  && markerMissingAfterOpen
				  && (activeVersion == QDir(cachePath).filePath("0"))
				  && RunPostOpenCacheSymlinkRegression(
					  cachePath,
					  mediaCache ? fixtures.openedMediaCache
								 : fixtures.openedCache,
					  cache, clearCaches, [guarded, mediaCache] {
						  return RunRefusedCacheReaderRegressions(guarded,
																  mediaCache);
					  });
			nativeLifecycleResults->Report(caseName,
										   passed && accountCleanup.cleanup());
		}
#else
		nativeLifecycleResults->Skip("post-open-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("post-open-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("post-clear-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("post-clear-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("clear-marker-rewrite-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("clear-marker-rewrite-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("logout-before-cache-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("logout-before-media-cache-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("failed-init-cache-access",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("failed-init-media-cache-access",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cache-stats-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("media-cache-stats-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cold-post-open-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cold-post-open-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cache-access-no-walk",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("media-cache-access-no-walk",
									 "protected-path-integration-disabled");
#endif
	} else {
		nativeLifecycleResults->Skip("post-open-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("post-open-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("post-clear-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("post-clear-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("clear-marker-rewrite-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("clear-marker-rewrite-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("logout-before-cache-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("logout-before-media-cache-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("failed-init-cache-access",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("failed-init-media-cache-access",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cache-stats-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("media-cache-stats-initialization",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cold-post-open-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cold-post-open-media-cache",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("cache-access-no-walk",
									 "protected-path-integration-disabled");
		nativeLifecycleResults->Skip("media-cache-access-no-walk",
									 "protected-path-integration-disabled");
	}
}

void RunProtectedCacheCleanupRegression(
	not_null<Main::Account *> stock, not_null<Main::Account *> pinned,
	const QString &stockCachePath, const QString &stockMediaCachePath,
	const QString &pinnedCachePath, const QString &pinnedMediaCachePath,
	std::shared_ptr<NativeLifecycleResults> nativeLifecycleResults) {
	if (!Core::MacProtectedPath::IntegrationTestActive()) {
		nativeLifecycleResults->Skip("protected-cache-cleanup",
									 "protected-path-integration-disabled");
		return;
	}
	nativeLifecycleResults->StartCase("protected-cache-cleanup");
	stock->session().data().clearLocalStorage();
	pinned->session().data().clearLocalStorage();
	stock->session().data().cache().sync();
	stock->session().data().cacheBigFile().sync();
	pinned->session().data().cache().sync();
	pinned->session().data().cacheBigFile().sync();
	const auto protectedCacheCleanupPassed
		= !Core::MacProtectedPath::CheckCachePath(
			  stockCachePath, "Tests::ProtectedCache::async-root")
		  && !Core::MacProtectedPath::CheckCachePath(
			  stockMediaCachePath, "Tests::ProtectedCache::async-media-root")
		  && !Core::MacProtectedPath::CheckCachePath(
			  pinnedCachePath, "Tests::ProtectedCache::async-file")
		  && !Core::MacProtectedPath::CheckCachePath(
			  pinnedMediaCachePath, "Tests::ProtectedCache::async-media-file");
	nativeLifecycleResults->Report("protected-cache-cleanup",
								   protectedCacheCleanupPassed);
	if (!protectedCacheCleanupPassed) {
		std::fprintf(stderr,
					 "Chat participants regression failed: asynchronous cache "
					 "cleanup accessed a protected target.\n");
	}
}

[[nodiscard]] bool
RunAiComposeApplyHandlerRegression(not_null<Window::Controller *> window,
								   not_null<Main::Account *> account,
								   bool supported, const char *stage) {
	const auto controller = window->sessionController();
	if (!controller || (&controller->session() != &account->session())
		|| (controller->session().aiComposeSupported() != supported)) {
		return false;
	}
	const auto chatId = ChatId(1051);
	const auto chat = controller->session().data().chat(chatId);
	const auto peer = not_null<PeerData *>(static_cast<PeerData *>(&*chat));
	if (!controller->session().user()->isLoaded()) {
		controller->session().api().processFullPeer(
			peer,
			RegressionChatFullReply(chatId, 2, u"+10000000001"_q, UserId(2)));
	}
	const auto history = controller->session().data().history(peer);
	controller->showPeerHistory(history);
	QCoreApplication::processEvents();
	const auto historyWidget = [&] {
		for (const auto child :
			 controller->content()->findChildren<QWidget *>()) {
			if (const auto result = dynamic_cast<HistoryWidget *>(child)) {
				return result;
			}
		}
		return static_cast<HistoryWidget *>(nullptr);
	}();
	if (!historyWidget) {
		return false;
	}
	const auto verify = [&](const char *handler, bool historyWidgetHandler,
							AiComposeApplyRegressionCounts before,
							int resolvesBefore) {
		const auto after = GetAiComposeApplyRegressionCounts();
		const auto expected = supported ? 1 : 0;
		const auto historyReads
			= after.historyWidgetDraftReads - before.historyWidgetDraftReads;
		const auto composeReads = after.composeControlsDraftReads
								  - before.composeControlsDraftReads;
		const auto dispatches = after.applyDispatches - before.applyDispatches;
		const auto resolves = account->session()
								  .data()
								  .aiComposeTones()
								  .resolveCallsForRegressionTest()
							  - resolvesBefore;
		const auto matches
			= historyWidgetHandler
				  ? (historyReads == expected && composeReads == 0)
				  : (historyReads == 0 && composeReads == expected);
		if (!matches || dispatches != expected || resolves != expected) {
			std::fprintf(stderr,
						 "AI apply lifecycle regression failed at %s / %s: "
						 "reads=%d/%d dispatches=%d resolves=%d expected=%d\n",
						 stage, handler, historyReads, composeReads, dispatches,
						 resolves, expected);
			return false;
		}
		return true;
	};

	auto tones = &account->session().data().aiComposeTones();
	auto readsBefore = GetAiComposeApplyRegressionCounts();
	auto resolvesBefore = tones->resolveCallsForRegressionTest();
	historyWidget->triggerAiApplyInPlaceForRegressionTest(u"lifecycle draft"_q);
	if (!verify("HistoryWidget", true, readsBefore, resolvesBefore)) {
		return false;
	}

	const auto repliesRootId = MsgId(1);
	const auto repliesRootFullId = FullMsgId(peer->id, repliesRootId);
	if (!controller->session().data().message(repliesRootFullId)) {
		const auto root = MTP_message(
			MTP_flags(MTPDmessage::Flag::f_from_id | MTPDmessage::Flag::f_out),
			MTP_int(int(repliesRootId.bare)),
			peerToMTP(controller->session().userPeerId()),
			MTPint(),	 // from_boosts_applied
			MTPstring(), // from_rank
			peerToMTP(peer->id),
			MTPPeer(), // saved_peer_id
			MTPMessageFwdHeader(),
			MTP_long(0), // via_bot_id
			MTPlong(),	 // via_business_bot_id
			MTPPeer(),	 // guestchat_via_from
			MTPMessageReplyHeader(),
			MTP_int(1), // date
			MTP_string(u"synthetic replies root"_q), MTP_messageMediaEmpty(),
			MTPReplyMarkup(), MTP_vector<MTPMessageEntity>(),
			MTP_int(0), // views
			MTP_int(0), // forwards
			MTPMessageReplies(),
			MTP_int(0), // edit_date
			MTPstring(), MTPlong(), MTPMessageReactions(),
			MTPVector<MTPRestrictionReason>(),
			MTP_int(0), // ttl_period
			MTPint(),	// quick_reply_shortcut_id
			MTPlong(),	// effect
			MTPFactCheck(),
			MTPint(),  // report_delivery_until_date
			MTPlong(), // paid_message_stars
			MTPSuggestedPost(),
			MTPint(),	 // schedule_repeat_period
			MTPstring(), // summary_from_language
			MTPRichMessage());
		if (!controller->session().data().addNewMessage(
				root, MessageFlags(), NewMessageType::Existing)) {
			return false;
		}
	}
	controller->showSection(
		std::make_shared<HistoryView::ChatMemento>(HistoryView::ChatViewId{
			.history = history,
			.repliesRootId = repliesRootId,
		}),
		Window::SectionShow::Way::ClearStack);
	QCoreApplication::processEvents();
	const auto chatWidget = [&] {
		for (const auto child :
			 controller->content()->findChildren<QWidget *>()) {
			if (const auto result
				= dynamic_cast<HistoryView::ChatWidget *>(child)) {
				return result;
			}
		}
		return static_cast<HistoryView::ChatWidget *>(nullptr);
	}();
	if (!chatWidget) {
		return false;
	}
	readsBefore = GetAiComposeApplyRegressionCounts();
	resolvesBefore = tones->resolveCallsForRegressionTest();
	chatWidget->triggerAiApplyInPlaceForRegressionTest(u"lifecycle draft"_q);
	return verify("ComposeControls", false, readsBefore, resolvesBefore);
}

[[nodiscard]] bool RunAiComposeApplySwitchRegression(
	not_null<Window::Controller *> window, not_null<Main::Account *> stock,
	not_null<Main::Account *> custom, not_null<Main::Account *> blocked) {
	const auto previousSlug = Api::AiApplyBoundSlug();
	Api::SetAiApplyBoundSlug(u"lifecycle-regression-missing-tone"_q);
	const auto restoreSlug = gsl::finally([=] {
		Api::SetAiApplyBoundSlug(previousSlug);
		ResetAiComposeApplyRegressionCounts();
	});
	ResetAiComposeApplyRegressionCounts();
	const auto run = [&](not_null<Main::Account *> account, bool supported,
						 const char *stage) {
		return RunAiComposeApplyHandlerRegression(window, account, supported,
												  stage);
	};
	if (!run(stock, true, "stock")) {
		return false;
	}
	window->showAccount(custom);
	if (!run(custom, false, "custom")) {
		return false;
	}
	window->showAccount(blocked);
	if (!run(blocked, false, "blocked")) {
		return false;
	}
	window->showAccount(stock);
	return run(stock, true, "stock after switch back");
}

[[nodiscard]] int StartChatParticipantsRegression(
	Main::Domain &domain, const ProtectedCacheFixtures &fixtures,
	std::shared_ptr<NativeLifecycleResults> nativeLifecycleResults,
	Fn<void(int)> done) {
	const auto authenticatedCacheOnly = qEnvironmentVariableIsSet(
		"TDESKTOP_AUTH_LIFECYCLE_REGRESSION_CACHE_ONLY");
	const auto injectedFailCases
		= qEnvironmentVariable("TDESKTOP_AUTH_LIFECYCLE_REGRESSION_FAIL_CASE")
			  .split(',', Qt::SkipEmptyParts);
	const auto shouldInjectFailure = [&](const char *name) {
		return injectedFailCases.contains(QString::fromLatin1(name));
	};
	const auto recordChatCase = [nativeLifecycleResults](const char *name,
														 bool passed,
														 const char *reason) {
		nativeLifecycleResults->Report(name, passed);
		if (!passed) {
			std::fprintf(stderr, "Chat participants regression failed: %s\n",
						 reason);
		}
	};
	const auto failPrerequisite = [&](const char *reason) {
		nativeLifecycleResults->StartCase("chat-participants-prerequisites");
		nativeLifecycleResults->Report("chat-participants-prerequisites",
									   false);
		nativeLifecycleResults->SkipUnreported(
			"dependency-chat-participants-prerequisites");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		return FailChatParticipantsRegression(reason);
	};
	ReportCallRegressionCheckpoint("chat participant regression begin");
	Api::Updates::setDeferredOnlineUpdatePhaseForRegressionTest(
		DeferredOnlineUpdatePhase::Setup);
	nativeLifecycleResults->StartCase("cache-concurrent-deletion");
	const auto cacheConcurrentDeletionPassed
		= (!Core::MacProtectedPath::IntegrationTestActive()
		   || RunCacheConcurrentDeletionRegression())
		  && !shouldInjectFailure("cache-concurrent-deletion");
	nativeLifecycleResults->Report("cache-concurrent-deletion",
								   cacheConcurrentDeletionPassed);
	nativeLifecycleResults->StartCase("chat-participants-prerequisites");
	// Stock, pinned, blank, boost and restored blocked accounts coexist here.
	constexpr auto requiredAccounts = 5;
	if (domain.accounts().size()
		> Main::Domain::kPremiumMaxAccounts - requiredAccounts) {
		return failPrerequisite(
			"not enough account slots for isolated lifecycle fixtures");
	}
	const auto selfId = UserId(1);
	const auto chatId = ChatId(1051);
	const auto stock = domain.add(MTP::Environment::Production);
	stock->mtp().stopForServerEnrollment();
	stock->setSessionUserId(selfId);
	const auto stockCachePath = stock->local().cachePath();
	const auto stockMediaCachePath = stock->local().cacheBigFilePath();
	const auto refusedDownload = FullMsgId(peerFromUser(selfId), MsgId(12345));
	if (!StoreRefusedDownloadHistory(stock, fixtures.cacheRoot + "/marker",
									 refusedDownload)) {
		return failPrerequisite(
			"could not persist the refused download-history fixture");
	}
	if (Core::MacProtectedPath::IntegrationTestActive()
		&& (!QDir().mkpath(QFileInfo(stockCachePath).absolutePath())
			|| !QDir().mkpath(QFileInfo(stockMediaCachePath).absolutePath())
			|| !QFile::link(fixtures.cacheRoot, stockCachePath)
			|| !QFile::link(fixtures.mediaCacheRoot, stockMediaCachePath))) {
		return failPrerequisite(
			"could not create protected cache-root symlink fixtures");
	}
	if (!stock->createSession(RegressionUser(selfId, true, QString()),
							  std::make_unique<Main::SessionSettings>())) {
		return failPrerequisite("could not create the stock test session");
	}
	const auto stockWasPremium = stock->session().premium();
	const auto restoreStockPremium = gsl::finally([&] {
		Expects(SetRegressionSessionPremium(&stock->session(), selfId,
											stockWasPremium));
	});
	if (!SetRegressionSessionPremium(&stock->session(), selfId, true)) {
		return failPrerequisite(
			"could not enable Premium for stock Settings search checks");
	}
	if (Core::MacProtectedPath::IntegrationTestActive()) {
		if (!RunRefusedDownloadHistoryRegression(&stock->session(),
												 refusedDownload)) {
			return failPrerequisite(
				"refused persisted download history was published");
		}
		std::fprintf(
			stderr, "Authenticated refused download history regression passed: "
					"entry without a live message remained unpublished.\n");
		stock->session().data().cache().sync();
		stock->session().data().cacheBigFile().sync();
		if (Core::MacProtectedPath::CheckCachePath(
				stockCachePath, "Tests::ProtectedCache::root")
			|| Core::MacProtectedPath::CheckCachePath(
				stockMediaCachePath, "Tests::ProtectedCache::media-root")) {
			return failPrerequisite(
				"authenticated session accessed a protected cache root");
		}
	}
	const auto stockChat = stock->session().data().chat(chatId);
	const auto stockPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*stockChat));
	if (!authenticatedCacheOnly) {
		stock->session().api().processFullPeer(
			stockPeer,
			RegressionStockChatFullReply(chatId, 1, QString(), UserId(2)));
		if (stock->session().user()->isLoaded()
			|| !stockChat->participants.empty()) {
			return failPrerequisite(
				"stock session accepted phone-free self in full chat info");
		}
		stock->session().api().processFullPeer(
			stockPeer, RegressionStockChatFullReply(
						   chatId, 2, u"+10000000001"_q, UserId(2)));
		if (!stock->session().user()->isLoaded()
			|| !HasExpectedParticipants(stockChat, UserId(2))) {
			return failPrerequisite(
				"stock session with phone did not load creator and members");
		}
	}

	const auto pinned = domain.add(MTP::Environment::Production);
	pinned->mtp().stopForServerEnrollment();
	if (!ConfigurePinnedServer(pinned, RegressionServerKey())) {
		return failPrerequisite("could not pin the custom test server");
	}
	pinned->setSessionUserId(selfId);
	const auto pinnedCachePath = pinned->local().cachePath();
	const auto pinnedMediaCachePath = pinned->local().cacheBigFilePath();
	if (Core::MacProtectedPath::IntegrationTestActive()
		&& (!QDir().mkpath(pinnedCachePath)
			|| !QDir().mkpath(pinnedMediaCachePath)
			|| !QFile::link(fixtures.cacheLeaf, pinnedCachePath + "/0")
			|| !QFile::link(fixtures.cacheLeaf + "/marker",
							pinnedCachePath + "/version")
			|| !QFile::link(fixtures.mediaCacheLeaf,
							pinnedMediaCachePath + "/0")
			|| !QFile::link(fixtures.mediaCacheLeaf + "/marker",
							pinnedMediaCachePath + "/version"))) {
		return failPrerequisite(
			"could not create protected cache-file symlink fixtures");
	}
	if (!pinned->createSession(RegressionUser(selfId, true, QString()),
							   std::make_unique<Main::SessionSettings>())) {
		return failPrerequisite("could not create the pinned test session");
	}
	if (stock->session().uniqueId() != pinned->session().uniqueId()) {
		return failPrerequisite(
			"stock and pinned sessions did not share the same user id");
	}
	const auto &stockTones = stock->session().data().aiComposeTones();
	const auto &pinnedTones = pinned->session().data().aiComposeTones();
	if (stockTones.refreshRequestsForRegressionTest() != 1
		|| !stockTones.periodicRefreshScheduledForRegressionTest()
		|| pinnedTones.refreshRequestsForRegressionTest() != 0
		|| pinnedTones.periodicRefreshScheduledForRegressionTest()) {
		return failPrerequisite(
			"tone refresh escaped the stock-session capability boundary");
	}
	if (authenticatedCacheOnly) {
		nativeLifecycleResults->Report("chat-participants-prerequisites", true);
		RunAuthenticatedCacheSymlinkCases(domain, fixtures, pinned,
										  pinnedCachePath, pinnedMediaCachePath,
										  nativeLifecycleResults);
		RunProtectedCacheCleanupRegression(
			stock, pinned, stockCachePath, stockMediaCachePath, pinnedCachePath,
			pinnedMediaCachePath, nativeLifecycleResults);
		nativeLifecycleResults->SkipUnreported("authenticated-cache-only");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		auto result = 0;
		if (!nativeLifecycleResults->Passed()) {
			result = FailChatParticipantsRegression(
				"authenticated cache regression failed");
		} else {
			std::fprintf(stderr,
						 "Authenticated cache regression cases passed.\n");
		}
		crl::on_main([=] { done(result); });
		return 0;
	}
	const auto capabilitiesMatch = [](const Main::Session &session,
									  bool supported) {
		return (session.callsSupported() == supported)
			   && (session.botAppsSupported() == supported)
			   && (session.paidFeaturesSupported() == supported)
			   && (session.storiesSupported() == supported)
			   && (session.exportSupported() == supported)
			   && (session.passportSupported() == supported)
			   && (session.aiComposeSupported() == supported)
			   && (Ui::AiComposeButtonAllowed(session.aiComposeSupported(),
											  false, true)
				   == supported)
			   && (session.serverTranslationSupported() == supported)
			   && (session.sharedFoldersSupported() == supported)
			   && (session.accountBioEditSupported() == supported)
			   && (session.accountUsernameEditSupported() == supported)
			   && (Main::details::noForwardsSupportedForPeer(session.user())
				   == supported)
			   && (Main::details::chatThemeEditingSupportedForPeer(
					   session.user())
				   == supported)
			   && (Main::details::scheduledMessagesSupportedForPeer(
					   session.user())
				   == supported);
	};
	const auto pinnedUserPeer = not_null<PeerData *>(
		static_cast<PeerData *>(&*pinned->session().user()));
	auto &app = Core::App();
	pinned->mtp().stopForServerEnrollment();
	const auto primary = app.activePrimaryWindow();
	if (!primary || !primary->isPrimary()) {
		return failPrerequisite(
			"primary window disappeared before online-update lifetime "
			"regression");
	}
	const auto fallbackAccount = not_null<Main::Account *>(&domain.active());
	if (fallbackAccount->sessionExists()) {
		return failPrerequisite(
			"initial logout fallback account unexpectedly had a session");
	}
	const auto fallbackAccountLifetime = base::make_weak(fallbackAccount.get());
	auto pinnedFallbackWindow = static_cast<Window::Controller *>(nullptr);
	auto fallbackAccountWindow = static_cast<Window::Controller *>(nullptr);
	auto fallbackWindowsOpen = true;
	const auto closeFallbackWindows = gsl::finally([&] {
		if (!fallbackWindowsOpen) {
			return;
		}
		if (const auto account = fallbackAccountLifetime.get();
			fallbackAccountWindow && account
			&& app.separateWindowFor(not_null<Main::Account *>(account))
				   == fallbackAccountWindow) {
			app.closeWindow(fallbackAccountWindow);
		}
		if (pinnedFallbackWindow
			&& app.separateWindowFor(pinned) == pinnedFallbackWindow) {
			app.closeWindow(pinnedFallbackWindow);
		}
	});
	primary->showAccount(stock);
	if (primary->maybeSession() != &stock->session()) {
		return failPrerequisite(
			"primary window did not switch to the stock session");
	}
	// Keep the initial sessionless account available as a stable logout
	// fallback. Activating stock schedules removeRedundantAccounts(), which
	// otherwise drops this account once the primary is rebound.
	if (app.separateWindowFor(fallbackAccount)) {
		return failPrerequisite(
			"initial logout fallback still owned the primary window");
	}
	fallbackAccountWindow = app.ensureSeparateWindowFor(fallbackAccount);
	primary->activate();
	if (!fallbackAccountWindow || fallbackAccountWindow == primary
		|| app.separateWindowFor(fallbackAccount) != fallbackAccountWindow
		|| app.activePrimaryWindow() != primary
		|| primary->maybeSession() != &stock->session()) {
		return failPrerequisite(
			"could not preserve the initial logout fallback window");
	}
	domain.activate(stock);
	if (!WaitForMainQueueBarrier()) {
		return failPrerequisite("main-thread queue did not drain after the "
								"initial session switch");
	}
	QCoreApplication::processEvents();
	if (!RunDeferredSwitchMutationRegression(
			*primary, *stock, *pinned, DeferredOnlineUpdateMutation::Remove,
			"remove-dispatch", "mutation-remove-deferred",
			SwitchUpdateClassification::MissingDeferred)) {
		return failPrerequisite(
			"switch fixture did not reject the removed deferred dispatch");
	}
	const auto pinnedBeforeRestoreRemoval
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	primary->showAccount(stock);
	QCoreApplication::processEvents();
	if (primary->maybeSession() != &stock->session()
		|| !WaitForDeferredSwitchUpdate(
			pinned->session(), pinnedBeforeRestoreRemoval.switchDeferred + 1)) {
		return failPrerequisite(
			"could not restore stock after the removed-dispatch mutation");
	}
	if (!RunDeferredSwitchMutationRegression(
			*primary, *stock, *pinned, DeferredOnlineUpdateMutation::Duplicate,
			"duplicate-dispatch", "mutation-duplicate-deferred",
			SwitchUpdateClassification::ExtraDeferred)) {
		return failPrerequisite(
			"switch fixture did not reject the duplicated deferred dispatch");
	}
	const auto pinnedBeforeRestoreDuplicate
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	primary->showAccount(stock);
	QCoreApplication::processEvents();
	if (primary->maybeSession() != &stock->session()
		|| !WaitForDeferredSwitchUpdate(
			pinned->session(),
			pinnedBeforeRestoreDuplicate.switchDeferred + 1)) {
		return failPrerequisite(
			"could not restore stock after the duplicated-dispatch mutation");
	}
	const auto stockToPinnedStockUpdates
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto stockToPinnedPinnedUpdates
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	primary->showAccount(pinned);
	const auto stockToPinnedInlineStock = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockToPinnedStockUpdates);
	const auto stockToPinnedInlinePinned = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		stockToPinnedPinnedUpdates);
	const auto stockToPinnedInlineMatches = ReportSwitchUpdateDeltas(
		"stock-to-pinned inline", stockToPinnedInlineStock, {0, 0},
		stockToPinnedInlinePinned, {1, 0});
	if (primary->maybeSession() != &pinned->session()
		|| !stockToPinnedInlineMatches || stockToPinnedInlineStock.total != 0
		|| stockToPinnedInlinePinned.total != 1) {
		return failPrerequisite(
			"stock-to-pinned switch did not update only the shown session "
			"inline");
	}
	QCoreApplication::processEvents();
	const auto stockToPinnedDeferredObserved = WaitForDeferredSwitchUpdate(
		stock->session(), stockToPinnedStockUpdates.switchDeferred + 1);
	const auto stockToPinnedDeferredStock = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockToPinnedStockUpdates);
	const auto stockToPinnedDeferredPinned = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		stockToPinnedPinnedUpdates);
	const auto stockToPinnedDeferredMatches = ReportSwitchUpdateDeltas(
		"stock-to-pinned deferred", stockToPinnedDeferredStock, {0, 1},
		stockToPinnedDeferredPinned, {1, 0});
	if (!WaitForMainQueueBarrier()
		|| !WaitForSessionSwitchUpdatesForTest(
			stock->session(),
			SessionSwitchUpdateCountForTest(stockToPinnedStockUpdates) + 1,
			pinned->session(),
			SessionSwitchUpdateCountForTest(stockToPinnedPinnedUpdates) + 1)
		|| !stockToPinnedDeferredObserved || !stockToPinnedDeferredMatches) {
		return failPrerequisite(
			"stock-to-pinned switch did not update the previous session once");
	}
	const auto pinnedToStockStockUpdates
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto pinnedToStockPinnedUpdates
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	primary->showAccount(stock);
	const auto pinnedToStockInlineStock = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedToStockStockUpdates);
	const auto pinnedToStockInlinePinned = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedToStockPinnedUpdates);
	const auto pinnedToStockInlineMatches = ReportSwitchUpdateDeltas(
		"pinned-to-stock inline", pinnedToStockInlineStock, {1, 0},
		pinnedToStockInlinePinned, {0, 0});
	if (primary->maybeSession() != &stock->session()
		|| !pinnedToStockInlineMatches || pinnedToStockInlineStock.total != 1
		|| pinnedToStockInlinePinned.total != 0) {
		return failPrerequisite(
			"pinned-to-stock switch did not update only the shown session "
			"inline");
	}
	QCoreApplication::processEvents();
	const auto pinnedToStockDeferredObserved = WaitForDeferredSwitchUpdate(
		pinned->session(), pinnedToStockPinnedUpdates.switchDeferred + 1);
	const auto pinnedToStockDeferredStock = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedToStockStockUpdates);
	const auto pinnedToStockDeferredPinned = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedToStockPinnedUpdates);
	const auto pinnedToStockDeferredMatches = ReportSwitchUpdateDeltas(
		"pinned-to-stock deferred", pinnedToStockDeferredStock, {1, 0},
		pinnedToStockDeferredPinned, {0, 1});
	if (!WaitForMainQueueBarrier()
		|| !WaitForSessionSwitchUpdatesForTest(
			stock->session(),
			SessionSwitchUpdateCountForTest(pinnedToStockStockUpdates) + 1,
			pinned->session(),
			SessionSwitchUpdateCountForTest(pinnedToStockPinnedUpdates) + 1)
		|| !pinnedToStockDeferredObserved || !pinnedToStockDeferredMatches) {
		return failPrerequisite(
			"pinned-to-stock switch did not update the previous session once");
	}
	const auto discarded = domain.add(MTP::Environment::Production);
	discarded->mtp().stopForServerEnrollment();
	discarded->setSessionUserId(selfId);
	// createSession() must persist the MTP config, so keep network access
	// stopped until the session exists, then block it before any switch update
	// can be dispatched.
	if (!discarded->createSession(RegressionUser(selfId, true, QString()),
								  std::make_unique<Main::SessionSettings>())) {
		return failPrerequisite(
			"could not create the previous-session teardown fixture");
	}
	discarded->mtp().dcOptions().constructBlocked();
	if (!discarded->mtp().dcOptions().blocked()
		|| discarded->mtp().isServerEnrollmentNetworkAllowed()) {
		return failPrerequisite(
			"previous-session teardown fixture was not blocked and paused");
	}
	if (discarded->session().uniqueId() != stock->session().uniqueId()) {
		return failPrerequisite(
			"previous-session teardown fixture did not share the stock user "
			"id");
	}
	if (discarded->session().aiComposeSupported()
		|| !RunAiComposeApplySwitchRegression(primary, stock, pinned, discarded)
		|| primary->maybeSession() != &stock->session()) {
		return failPrerequisite(
			"AI apply handlers read or dispatched draft text for an "
			"unsupported "
			"session, or stopped working after switching back to stock");
	}
	if (!WaitForMainQueueBarrier()) {
		return failPrerequisite(
			"main-thread queue did not drain after blocked-session setup");
	}
	const auto stockSetupDispatchesBeforeQueuedSwitches
		= stock->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto pinnedSetupDispatchesBeforeQueuedSwitches
		= pinned->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto stockSetupPending = DeferredOnlineUpdateDispatchOutstanding(
		stockSetupDispatchesBeforeQueuedSwitches,
		DeferredOnlineUpdatePhase::Setup);
	const auto pinnedSetupPending = DeferredOnlineUpdateDispatchOutstanding(
		pinnedSetupDispatchesBeforeQueuedSwitches,
		DeferredOnlineUpdatePhase::Setup);
	if (stockSetupPending || pinnedSetupPending) {
		return failPrerequisite(
			"setup switch callbacks were pending after the main queue barrier");
	}
	const auto queuedDispatchesRemainBounded = [&](const char *observation) {
		const auto stockCurrent
			= stock->session()
				  .updates()
				  .deferredOnlineUpdateDispatchCountsForRegressionTest();
		const auto pinnedCurrent
			= pinned->session()
				  .updates()
				  .deferredOnlineUpdateDispatchCountsForRegressionTest();
		const auto stockDelta = DeferredOnlineUpdateDispatchDelta(
			stockCurrent, stockSetupDispatchesBeforeQueuedSwitches);
		const auto pinnedDelta = DeferredOnlineUpdateDispatchDelta(
			pinnedCurrent, pinnedSetupDispatchesBeforeQueuedSwitches);
		ReportDeferredOnlineUpdateDispatchDeltas(observation, stockDelta,
												 pinnedDelta);
		return (stockDelta.setupEnqueued == 1)
			   && (pinnedDelta.setupEnqueued == 1)
			   && (stockDelta.closeSwitchEnqueued == 0)
			   && (pinnedDelta.closeSwitchEnqueued == 0);
	};
	const auto stockBeforeQueuedSwitches
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto pinnedBeforeQueuedSwitches
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	const auto discardedBeforeQueuedSwitches
		= discarded->session().updates().onlineUpdateCountsForRegressionTest();
	primary->showAccount(pinned);
	const auto stockQueuedFirst = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeQueuedSwitches);
	const auto pinnedQueuedFirst = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeQueuedSwitches);
	const auto discardedQueuedFirst = OnlineUpdateDelta(
		discarded->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedBeforeQueuedSwitches);
	const auto queuedFirstMatches = ReportSwitchUpdateDeltas(
		"queued stock-to-pinned inline", stockQueuedFirst, {0, 0},
		pinnedQueuedFirst, {1, 0}, &discardedQueuedFirst, "discarded", {0, 0});
	if (primary->maybeSession() != &pinned->session() || !queuedFirstMatches
		|| stockQueuedFirst.total != 0 || pinnedQueuedFirst.total != 1
		|| discardedQueuedFirst.total != 0) {
		return failPrerequisite(
			"queued stock-to-pinned switch missed its inline session update");
	}
	primary->showAccount(discarded);
	const auto stockQueuedSecond = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeQueuedSwitches);
	const auto pinnedQueuedSecond = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeQueuedSwitches);
	const auto discardedQueuedSecond = OnlineUpdateDelta(
		discarded->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedBeforeQueuedSwitches);
	const auto queuedSecondMatches = ReportSwitchUpdateDeltas(
		"queued pinned-to-teardown inline", stockQueuedSecond, {0, 0},
		pinnedQueuedSecond, {1, 0}, &discardedQueuedSecond, "discarded",
		{1, 0});
	if (primary->maybeSession() != &discarded->session() || !queuedSecondMatches
		|| stockQueuedSecond.total != 0 || pinnedQueuedSecond.total != 1
		|| discardedQueuedSecond.total != 1) {
		return failPrerequisite(
			"queued pinned-to-teardown switch missed its inline session "
			"update");
	}
	primary->showAccount(stock);
	const auto stockQueuedThird = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeQueuedSwitches);
	const auto pinnedQueuedThird = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeQueuedSwitches);
	const auto discardedQueuedThird = OnlineUpdateDelta(
		discarded->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedBeforeQueuedSwitches);
	const auto queuedThirdMatches = ReportSwitchUpdateDeltas(
		"queued teardown-to-stock inline", stockQueuedThird, {1, 0},
		pinnedQueuedThird, {1, 0}, &discardedQueuedThird, "discarded", {1, 0});
	if (primary->maybeSession() != &stock->session() || !queuedThirdMatches
		|| stockQueuedThird.total != 1 || pinnedQueuedThird.total != 1
		|| discardedQueuedThird.total != 1) {
		return failPrerequisite(
			"queued teardown-to-stock switch missed its inline session update");
	}
	if (!queuedDispatchesRemainBounded("after queued switch fixture")) {
		return failPrerequisite(
			"queued switch fixture enqueued an extra live-session update");
	}
	if (fallbackAccountLifetime.get() != fallbackAccount.get()
		|| fallbackAccount->sessionExists()
		|| app.separateWindowFor(fallbackAccount) != fallbackAccountWindow) {
		return failPrerequisite(
			"preserved logout fallback account did not survive setup");
	}
	const auto pinnedFallbackWindowBefore = app.separateWindowFor(pinned);
	if (pinnedFallbackWindowBefore) {
		return failPrerequisite(
			"pinned account already had a primary window before isolation");
	}
	const auto pinnedWindowSetupBefore
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	const auto stockWindowSetupBefore
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto discardedWindowSetupBefore
		= discarded->session().updates().onlineUpdateCountsForRegressionTest();
	const auto pinnedWindowDispatchesBefore
		= pinned->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto stockWindowDispatchesBefore
		= stock->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	pinnedFallbackWindow = app.ensureSeparateWindowFor(pinned);
	const auto pinnedFallbackWindowSetupInline = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedWindowSetupBefore);
	const auto stockFallbackWindowSetupInline = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockWindowSetupBefore);
	const auto discardedFallbackWindowSetupInline = OnlineUpdateDelta(
		discarded->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedWindowSetupBefore);
	const auto pinnedFallbackWindowSetupInlineMatches
		= ReportSwitchUpdateDeltas("pinned fallback window setup inline",
								   stockFallbackWindowSetupInline, {0, 0},
								   pinnedFallbackWindowSetupInline, {1, 0},
								   &discardedFallbackWindowSetupInline,
								   "discarded", {0, 0});
	const auto pinnedWindowDispatchesAfter
		= pinned->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto stockWindowDispatchesAfter
		= stock->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto pinnedFallbackWindowDispatchDelta
		= DeferredOnlineUpdateDispatchDelta(pinnedWindowDispatchesAfter,
											pinnedWindowDispatchesBefore);
	const auto stockFallbackWindowDispatchDelta
		= DeferredOnlineUpdateDispatchDelta(stockWindowDispatchesAfter,
											stockWindowDispatchesBefore);
	ReportDeferredOnlineUpdateDispatchDeltas("pinned fallback window setup",
											 stockFallbackWindowDispatchDelta,
											 pinnedFallbackWindowDispatchDelta);
	const auto pinnedFallbackWindowDispatchesMatch
		= (stockFallbackWindowDispatchDelta.setupEnqueued == 0)
		  && (stockFallbackWindowDispatchDelta.closeSwitchEnqueued == 0)
		  && (pinnedFallbackWindowDispatchDelta.setupEnqueued == 1)
		  && (pinnedFallbackWindowDispatchDelta.closeSwitchEnqueued == 0);
	if (!pinnedFallbackWindowSetupInlineMatches
		|| !pinnedFallbackWindowDispatchesMatch) {
		return failPrerequisite(
			"pinned fallback window setup did not match its separate update");
	}
	primary->activate();
	if (!pinnedFallbackWindow || !fallbackAccountWindow
		|| !pinnedFallbackWindow->isPrimary()
		|| app.separateWindowFor(pinned) != pinnedFallbackWindow
		|| !fallbackAccountWindow->isPrimary()
		|| app.separateWindowFor(fallbackAccount) != fallbackAccountWindow
		|| app.separateWindowFor(stock) != primary
		|| app.activePrimaryWindow() != primary
		|| primary->maybeSession() != &stock->session()) {
		return failPrerequisite(
			"could not stabilize logout fallback windows before teardown");
	}
	const auto stockAfterFallbackWindowSetup
		= stock->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto pinnedAfterFallbackWindowSetup
		= pinned->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	ReportDeferredOnlineUpdateDispatchCounts(
		"before destroyed-session teardown", stockAfterFallbackWindowSetup,
		pinnedAfterFallbackWindowSetup);
	if (DeferredOnlineUpdateDispatchOutstanding(
			stockAfterFallbackWindowSetup, DeferredOnlineUpdatePhase::Setup)
			!= 1
		|| DeferredOnlineUpdateDispatchOutstanding(
			   pinnedAfterFallbackWindowSetup, DeferredOnlineUpdatePhase::Setup)
			   != 2) {
		return failPrerequisite("queued switch callbacks did not remain "
								"pending through window setup");
	}
	const auto teardownDispatchesRemainBounded = [&](const char *observation) {
		const auto stockCurrent
			= stock->session()
				  .updates()
				  .deferredOnlineUpdateDispatchCountsForRegressionTest();
		const auto pinnedCurrent
			= pinned->session()
				  .updates()
				  .deferredOnlineUpdateDispatchCountsForRegressionTest();
		const auto stockDelta = DeferredOnlineUpdateDispatchDelta(
			stockCurrent, stockAfterFallbackWindowSetup);
		const auto pinnedDelta = DeferredOnlineUpdateDispatchDelta(
			pinnedCurrent, pinnedAfterFallbackWindowSetup);
		ReportDeferredOnlineUpdateDispatchDeltas(observation, stockDelta,
												 pinnedDelta);
		return (stockDelta.setupEnqueued == 0)
			   && (pinnedDelta.setupEnqueued == 0)
			   && (stockDelta.closeSwitchEnqueued == 0)
			   && (pinnedDelta.closeSwitchEnqueued == 0);
	};
	const auto discardedAtTeardown = discardedQueuedThird;
	const auto discardedWindowSetupStockBefore
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto discardedWindowSetupPinnedBefore
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	const auto discardedWindowSetupOnlineBefore
		= discarded->session().updates().onlineUpdateCountsForRegressionTest();
	const auto discardedWindowDispatchesBefore
		= discarded->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	// Exercise logout closing discarded's own primary account window.
	const auto discardedWindow = app.ensureSeparateWindowFor(discarded);
	const auto discardedWindowSetupStock = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedWindowSetupStockBefore);
	const auto discardedWindowSetupPinned = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedWindowSetupPinnedBefore);
	const auto discardedWindowSetupInline = OnlineUpdateDelta(
		discarded->session().updates().onlineUpdateCountsForRegressionTest(),
		discardedWindowSetupOnlineBefore);
	const auto discardedWindowSetupDispatches
		= DeferredOnlineUpdateDispatchDelta(
			discarded->session()
				.updates()
				.deferredOnlineUpdateDispatchCountsForRegressionTest(),
			discardedWindowDispatchesBefore);
	const auto discardedWindowSetupInlineMatches = ReportSwitchUpdateDeltas(
		"discarded primary window setup inline", discardedWindowSetupStock,
		{0, 0}, discardedWindowSetupPinned, {0, 0}, &discardedWindowSetupInline,
		"discarded-window-setup", {1, 0});
	std::fprintf(
		stderr,
		"Deferred online callback delta: observation=discarded primary "
		"window setup discarded{setup_enqueued=%d setup_executed=%d "
		"close_enqueued=%d close_executed=%d}\n",
		discardedWindowSetupDispatches.setupEnqueued,
		discardedWindowSetupDispatches.setupExecuted,
		discardedWindowSetupDispatches.closeSwitchEnqueued,
		discardedWindowSetupDispatches.closeSwitchExecuted);
	primary->activate();
	if (!teardownDispatchesRemainBounded(
			"after discarded primary window creation")) {
		return failPrerequisite(
			"discarded primary window creation enqueued an extra live-session "
			"update");
	}
	const auto discardedController
		= discardedWindow ? discardedWindow->sessionController() : nullptr;
	if (!discardedController || !discardedWindow->isPrimary()
		|| app.separateWindowFor(discarded) != discardedWindow
		|| app.activePrimaryWindow() != primary
		|| primary->maybeSession() != &stock->session()) {
		return failPrerequisite(
			"could not stabilize the primary controller for deferred "
			"call-link teardown");
	}
	if (!discardedWindowSetupInlineMatches
		|| discardedWindowSetupDispatches.setupEnqueued != 1
		|| discardedWindowSetupDispatches.closeSwitchEnqueued != 0) {
		return failPrerequisite(
			"discarded primary window setup did not produce its isolated "
			"session update");
	}
	auto closeSwitchPhase = ScopedDeferredOnlineUpdatePhase(
		DeferredOnlineUpdatePhase::CloseSwitch);
	const auto destroyedSessionChannelId = ChannelId(3051);
	PrepareRegressionChannel(
		discarded->session().data().channel(destroyedSessionChannelId));
	const auto discardedLifetime = base::make_weak(discarded.get());
	ResetCallStartRegressionForTest();
	ReportCallRegressionCheckpoint("destroyed-session link begin");
	discardedController->showPeerByLink(Window::PeerByLinkInfo{
		.usernameOrId = destroyedSessionChannelId,
		.voicechatHash = u"destroyed-session"_q,
	});
	ReportCallRegressionCheckpoint("destroyed-session link dispatched");
	if (!teardownDispatchesRemainBounded(
			"after destroyed-session link dispatch")) {
		return failPrerequisite(
			"destroyed-session link dispatch enqueued an extra "
			"live-session update");
	}
	const auto discardedServerCacheBindingFiles
		= discarded->local().serverCacheBindingFilesForRegressionTest();
	const auto tokenText
		= QByteArray("12345:AbCdEf0123456789012345678901234567890");
	const auto token
		= Core::TelegramBotToken::Create(QString::fromLatin1(tokenText));
	if (!token || !discarded->local().writeTelegramStickerBotToken(*token)
		|| !discarded->local().telegramStickerBotToken()) {
		return failPrerequisite(
			"could not store the logout regression bot token");
	}
	const auto accountPath
		= QFileInfo(discardedServerCacheBindingFiles.front()).absolutePath();
	discarded->forcedLogOut();
	if (discarded->local().telegramStickerBotToken()) {
		return failPrerequisite("logout retained the Telegram bot token");
	}
	auto accountFiles
		= QDirIterator(accountPath, QDir::Files | QDir::Hidden | QDir::System,
					   QDirIterator::Subdirectories);
	while (accountFiles.hasNext()) {
		auto file = QFile(accountFiles.next());
		if (!file.open(QIODevice::ReadOnly)) {
			if (!QFileInfo::exists(file.fileName())) {
				continue;
			}
			return failPrerequisite("could not inspect logout account data");
		}
		if (file.readAll().contains(tokenText)) {
			return failPrerequisite("logout retained readable bot token data");
		}
	}
	if (!teardownDispatchesRemainBounded("after destroyed-session logout")) {
		return failPrerequisite(
			"destroyed-session logout enqueued an extra live-session update");
	}
	if (discarded->sessionExists() || &domain.active() != stock.get()
		|| app.activePrimaryWindow() != primary
		|| primary->maybeSession() != &stock->session()) {
		return failPrerequisite(
			"logout changed stock primary ownership or kept the teardown "
			"session alive");
	}
	ReportCallRegressionCheckpoint("destroyed-session logout complete");
	if (!WaitForMainQueueBarrier()) {
		return failPrerequisite(
			"main-thread queue did not drain after call-link session "
			"destruction");
	}
	if (!WaitForBindingFilesRemovedForRegression(
			discardedServerCacheBindingFiles)) {
		return failPrerequisite(
			"previous-session logout did not clear its cache binding");
	}
	QCoreApplication::processEvents();
	ReportCallRegressionCheckpoint("destroyed-session events processed");
	closeSwitchPhase.restore();
	if (!teardownDispatchesRemainBounded(
			"after destroyed-session event processing")) {
		return failPrerequisite(
			"destroyed-session event processing enqueued an extra "
			"live-session update");
	}
	if (!discardedLifetime.empty()) {
		return failPrerequisite(
			"previous-session account survived after its window closed");
	}
	const auto queuedStockDeferredObserved = WaitForDeferredSwitchUpdate(
		stock->session(), stockBeforeQueuedSwitches.switchDeferred + 1);
	const auto queuedPinnedDeferredObserved = WaitForDeferredSwitchUpdate(
		pinned->session(), pinnedBeforeQueuedSwitches.switchDeferred + 2);
	const auto stockQueuedDeferred = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeQueuedSwitches);
	auto pinnedQueuedDeferred = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeQueuedSwitches);
	pinnedQueuedDeferred.total
		-= pinnedFallbackWindowSetupInline.total
		   + pinnedFallbackWindowDispatchDelta.setupEnqueued;
	pinnedQueuedDeferred.other -= pinnedFallbackWindowSetupInline.other;
	pinnedQueuedDeferred.switchInline
		-= pinnedFallbackWindowSetupInline.switchInline;
	pinnedQueuedDeferred.switchDeferred
		-= pinnedFallbackWindowDispatchDelta.setupEnqueued;
	const auto queuedDeferredMatches = ReportSwitchUpdateDeltas(
		"queued switch teardown deferred", stockQueuedDeferred, {1, 1},
		pinnedQueuedDeferred, {1, 1}, &discardedAtTeardown,
		"discarded-at-teardown", {1, 0});
	const auto stockQueuedDispatches = DeferredOnlineUpdateDispatchDelta(
		stock->session()
			.updates()
			.deferredOnlineUpdateDispatchCountsForRegressionTest(),
		stockSetupDispatchesBeforeQueuedSwitches);
	const auto pinnedQueuedDispatches = DeferredOnlineUpdateDispatchDelta(
		pinned->session()
			.updates()
			.deferredOnlineUpdateDispatchCountsForRegressionTest(),
		pinnedSetupDispatchesBeforeQueuedSwitches);
	ReportDeferredOnlineUpdateDispatchDeltas(
		"queued switch teardown dispatches", stockQueuedDispatches,
		pinnedQueuedDispatches);
	const auto queuedDispatchCountsMatch
		= (stockQueuedDispatches.setupEnqueued == 1)
		  && (stockQueuedDispatches.setupExecuted == 1)
		  && (stockQueuedDispatches.closeSwitchEnqueued == 0)
		  && (stockQueuedDispatches.closeSwitchExecuted == 0)
		  && (pinnedQueuedDispatches.setupEnqueued == 2)
		  && (pinnedQueuedDispatches.setupExecuted == 2)
		  && (pinnedQueuedDispatches.closeSwitchEnqueued == 0)
		  && (pinnedQueuedDispatches.closeSwitchExecuted == 0);
	const auto destroyedSessionEvents = GetCallStartRegressionSnapshotForTest();
	if (!destroyedSessionEvents.navigationEvents.empty()
		|| !destroyedSessionEvents.openedPeers.empty()) {
		return failPrerequisite(
			"deferred call-link callback ran after session destruction");
	}
	if (!WaitForMainQueueBarrier()
		|| !WaitForSessionSwitchUpdatesForTest(
			stock->session(),
			SessionSwitchUpdateCountForTest(stockBeforeQueuedSwitches) + 2,
			pinned->session(),
			SessionSwitchUpdateCountForTest(pinnedBeforeQueuedSwitches) + 2
				+ pinnedFallbackWindowSetupInline.switchInline
				+ pinnedFallbackWindowDispatchDelta.setupEnqueued)
		|| !queuedStockDeferredObserved || !queuedPinnedDeferredObserved
		|| !queuedDeferredMatches || !queuedDispatchCountsMatch) {
		return failPrerequisite(
			"queued live and destroyed-session updates reached the wrong "
			"sessions");
	}
	app.closeWindow(fallbackAccountWindow);
	app.closeWindow(pinnedFallbackWindow);
	fallbackWindowsOpen = false;
	primary->activate();
	domain.removeRedundantAccounts();
	if (app.separateWindowFor(pinned) != nullptr
		|| !fallbackAccountLifetime.empty()
		|| app.activePrimaryWindow() != primary
		|| primary->maybeSession() != &stock->session()
		|| !WaitForMainQueueBarrier()) {
		return failPrerequisite(
			"could not restore the stock primary after logout fallback setup");
	}
	const auto stockDcOptionsBeforeDeferredLink
		= MTP::DcOptions(MTP::Environment::Production).serialize();
	stock->mtp().dcOptions().constructBlocked();
	const auto replacedController = primary->sessionController();
	if (!replacedController) {
		return failPrerequisite(
			"primary stock controller disappeared before deferred link test");
	}
	const auto replacedControllerWeak = base::make_weak(replacedController);
	const auto replacedSessionChannelId = ChannelId(3052);
	PrepareRegressionChannel(
		stock->session().data().channel(replacedSessionChannelId));
	ResetCallStartRegressionForTest();
	ReportCallRegressionCheckpoint("replaced-session link begin");
	replacedController->showPeerByLink(Window::PeerByLinkInfo{
		.usernameOrId = replacedSessionChannelId,
		.voicechatHash = u"replaced-session"_q,
	});
	ReportCallRegressionCheckpoint("replaced-session link dispatched");
	primary->showAccount(pinned);
	primary->showAccount(stock);
	stock->mtp().dcOptions().constructUnenrolled();
	if (!stock->mtp().dcOptions().constructFromSerialized(
			stockDcOptionsBeforeDeferredLink)) {
		return failPrerequisite(
			"could not restore stock DC options after deferred link test");
	}
	if (!WaitForMainQueueBarrier()) {
		return failPrerequisite(
			"main-thread queue did not drain after call-link session "
			"replacement");
	}
	QCoreApplication::processEvents();
	ReportCallRegressionCheckpoint("replaced-session events processed");
	if (replacedControllerWeak.get()
		|| primary->maybeSession() != &stock->session()
		|| !GetCallStartRegressionSnapshotForTest().navigationEvents.empty()
		|| !GetCallStartRegressionSnapshotForTest().openedPeers.empty()) {
		return failPrerequisite(
			"deferred call-link callback ran after session replacement");
	}
	auto pinnedWindow = app.ensureSeparateWindowFor(pinned);
	if (app.separateWindowFor(pinned) != pinnedWindow) {
		return failPrerequisite(
			"pinned window was not mapped before the primary closed");
	}
	if (!stock->sessionExists() || !pinned->sessionExists()) {
		return failPrerequisite(
			"live previous-session fixtures disappeared before primary close");
	}
	// The pinned account owns a window, so the pinned id is taken. Switching
	// the primary here must not rebind it: the pinned window is shown and the
	// primary stays on the stock account. Every account lookup must keep
	// returning a window bound to the account it was asked for, and every
	// window must stay registered under its own id.
	const auto stockBeforeCollision
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto pinnedBeforeCollision
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	primary->showAccount(pinned);
	const auto stockCollisionInline = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeCollision);
	const auto pinnedCollisionInline = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeCollision);
	const auto collisionInlineMatches = ReportSwitchUpdateDeltas(
		"window collision inline", stockCollisionInline, {0, 0},
		pinnedCollisionInline, {0, 0});
	const auto stockLookup = app.windowFor(stock);
	const auto pinnedLookup = app.windowFor(pinned);
	if (primary->maybeSession() != &stock->session()
		|| app.activePrimaryWindow() != pinnedWindow || stockLookup != primary
		|| pinnedLookup != pinnedWindow
		|| &stockLookup->account() != stock.get()
		|| &pinnedLookup->account() != pinned.get()
		|| app.separateWindowFor(stock) != primary
		|| app.separateWindowFor(pinned) != pinnedWindow
		|| app.separateWindowFor(primary->id()) != primary
		|| app.separateWindowFor(pinnedWindow->id()) != pinnedWindow
		|| !collisionInlineMatches || stockCollisionInline.total != 0
		|| pinnedCollisionInline.total != 0) {
		return failPrerequisite(
			"primary switch to an account owning a window left an account "
			"lookup on a window bound to another account");
	}
	QCoreApplication::processEvents();
	const auto stockCollisionDeferred = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeCollision);
	const auto pinnedCollisionDeferred = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeCollision);
	// clang-format off
	const auto collisionDeferredMatches = ReportSwitchUpdateDeltas(
		"window collision after event processing",
		stockCollisionDeferred,
		{0, 0},
		pinnedCollisionDeferred,
		{0, 0});
	// clang-format on
	if (!collisionDeferredMatches) {
		return failPrerequisite(
			"window collision produced a switch-caused online update");
	}
	// Free the pinned id, then run the queued-switch teardown on a switch that
	// is allowed: the previous-session update is queued for the stock session,
	// the originating window closes synchronously before the dispatch, and the
	// queued update must reach the stock session once, with no deferred update
	// of its own for the newly shown session.
	app.closeWindow(pinnedWindow);
	if (app.separateWindowFor(pinned) != nullptr
		|| app.separateWindowFor(stock) != primary
		|| app.activePrimaryWindow() != primary) {
		return failPrerequisite(
			"closed account window stayed mapped to the pinned account");
	}
	// A window for a brand-new account, which has no session, keeps one window
	// registered while the originating window closes. A new account cannot have
	// a window yet, so its id is free, and with no session behind it that
	// window cannot answer an online update: the stock count dispatched below
	// is the queued previous-session update and nothing else.
	const auto blank = domain.add(MTP::Environment::Production);
	blank->mtp().stopForServerEnrollment();
	const auto blankWindow = app.ensureSeparateWindowFor(blank);
	if (app.separateWindowFor(blank) != blankWindow
		|| blankWindow->sessionController() != nullptr) {
		// clang-format off
		std::fprintf(
			stderr,
			"Blank window fixture: mapped=%d controller=%p\n",
			app.separateWindowFor(blank) == blankWindow,
			static_cast<void *>(blankWindow->sessionController()));
		// clang-format on
		return failPrerequisite(
			"blank window fixture was not mapped before the close");
	}
	domain.activate(blank.get());
	if (&domain.active() != blank.get()) {
		return failPrerequisite(
			"blank account was not active before the primary close");
	}
	const auto stockSetupBeforeCompletion
		= stock->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto pinnedSetupBeforeCompletion
		= pinned->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	// clang-format off
	ReportDeferredOnlineUpdateDispatchCounts(
		"setup before bounded completion",
		stockSetupBeforeCompletion,
		pinnedSetupBeforeCompletion);
	// clang-format on
	const auto stockSetupOnlineUpdatesBeforeCompletion
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto pinnedSetupOnlineUpdatesBeforeCompletion
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	const auto setupDispatchesSettled
		// clang-format off
		= WaitForDeferredOnlineUpdateDispatchesToSettle(
			stock->session(),
			pinned->session(),
			DeferredOnlineUpdatePhase::Setup);
	// clang-format on
	const auto stockCloseSwitchDispatchBaseline
		= stock->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	const auto pinnedCloseSwitchDispatchBaseline
		= pinned->session()
			  .updates()
			  .deferredOnlineUpdateDispatchCountsForRegressionTest();
	// clang-format off
	ReportDeferredOnlineUpdateDispatchCounts(
		"close baseline after bounded setup completion",
		stockCloseSwitchDispatchBaseline,
		pinnedCloseSwitchDispatchBaseline);
	// clang-format on
	const auto stockSetupOutstandingAtBaseline
		= DeferredOnlineUpdateDispatchOutstanding(
			stockCloseSwitchDispatchBaseline, DeferredOnlineUpdatePhase::Setup);
	const auto pinnedSetupOutstandingAtBaseline
		= DeferredOnlineUpdateDispatchOutstanding(
			pinnedCloseSwitchDispatchBaseline,
			DeferredOnlineUpdatePhase::Setup);
	// clang-format off
	std::fprintf(
		stderr,
		"Deferred online callback setup observation: settled=%d "
		"deadline_ms=%d outstanding={stock=%d pinned=%d}\n",
		setupDispatchesSettled,
		kDeferredSwitchDispatchDeadlineMs,
		stockSetupOutstandingAtBaseline,
		pinnedSetupOutstandingAtBaseline);
	// clang-format on
	if (!setupDispatchesSettled || stockSetupOutstandingAtBaseline != 0
		|| pinnedSetupOutstandingAtBaseline != 0) {
		const auto stockSetupOnlineUpdates = OnlineUpdateDelta(
			stock->session().updates().onlineUpdateCountsForRegressionTest(),
			stockSetupOnlineUpdatesBeforeCompletion);
		const auto pinnedSetupOnlineUpdates = OnlineUpdateDelta(
			pinned->session().updates().onlineUpdateCountsForRegressionTest(),
			pinnedSetupOnlineUpdatesBeforeCompletion);
		const auto stockSetupExpectedDeferred
			= stockCloseSwitchDispatchBaseline.setupEnqueued
			  - stockSetupBeforeCompletion.setupExecuted;
		const auto pinnedSetupExpectedDeferred
			= pinnedCloseSwitchDispatchBaseline.setupEnqueued
			  - pinnedSetupBeforeCompletion.setupExecuted;
		// clang-format off
		const auto setupOnlineUpdatesMatch = ReportSwitchUpdateDeltas(
			"setup completion before close baseline",
			stockSetupOnlineUpdates,
			{0, stockSetupExpectedDeferred},
			pinnedSetupOnlineUpdates,
			{0, pinnedSetupExpectedDeferred});
		// clang-format on
		if (!setupOnlineUpdatesMatch) {
			std::fprintf(stderr,
						 "Setup callback update deltas did not match the "
						 "deferred dispatch counts.\n");
		}
		return failPrerequisite(
			"setup deferred switch callbacks remained outstanding at close "
			"baseline");
	}
	const auto stockBeforeCloseSwitch
		= stock->session().updates().onlineUpdateCountsForRegressionTest();
	const auto pinnedBeforeCloseSwitch
		= pinned->session().updates().onlineUpdateCountsForRegressionTest();
	auto closeDispatchesSettled = false;
	auto closeSwitchEnqueuesMatch = false;
	auto stockAfterCloseSwitchDispatches = DeferredOnlineUpdateDispatchCounts();
	auto pinnedAfterCloseSwitchDispatches
		= DeferredOnlineUpdateDispatchCounts();
	auto phase = ScopedDeferredOnlineUpdatePhase(
		DeferredOnlineUpdatePhase::CloseSwitch);
	primary->showAccount(pinned);
	stockAfterCloseSwitchDispatches = DeferredOnlineUpdateDispatchDelta(
		stock->session()
			.updates()
			.deferredOnlineUpdateDispatchCountsForRegressionTest(),
		stockCloseSwitchDispatchBaseline);
	pinnedAfterCloseSwitchDispatches = DeferredOnlineUpdateDispatchDelta(
		pinned->session()
			.updates()
			.deferredOnlineUpdateDispatchCountsForRegressionTest(),
		pinnedCloseSwitchDispatchBaseline);
	// clang-format off
	ReportDeferredOnlineUpdateDispatchCounts(
		"after close switch",
		stockAfterCloseSwitchDispatches,
		pinnedAfterCloseSwitchDispatches);
	// clang-format on
	closeSwitchEnqueuesMatch
		= stockAfterCloseSwitchDispatches.setupEnqueued == 0
		  && stockAfterCloseSwitchDispatches.setupExecuted == 0
		  && stockAfterCloseSwitchDispatches.closeSwitchEnqueued == 1
		  && stockAfterCloseSwitchDispatches.closeSwitchExecuted == 0
		  && pinnedAfterCloseSwitchDispatches.setupEnqueued == 0
		  && pinnedAfterCloseSwitchDispatches.setupExecuted == 0
		  && pinnedAfterCloseSwitchDispatches.closeSwitchEnqueued == 0
		  && pinnedAfterCloseSwitchDispatches.closeSwitchExecuted == 0;
	const auto stockCloseSwitchInline = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeCloseSwitch);
	const auto pinnedCloseSwitchInline = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeCloseSwitch);
	// clang-format off
	const auto closeSwitchInlineMatches = ReportSwitchUpdateDeltas(
		"stock-to-pinned close-switch inline",
		stockCloseSwitchInline,
		{0, 0},
		pinnedCloseSwitchInline,
		{1, 0});
	// clang-format on
	if (primary->maybeSession() != &pinned->session()
		|| !closeSwitchInlineMatches || stockCloseSwitchInline.total != 0
		|| pinnedCloseSwitchInline.total != 1) {
		return failPrerequisite(
			"stock-to-pinned close switch missed its inline session update");
	}
	// The switch is registered under the pinned id, not the stock one it came
	// from, so no lookup can answer with a window of another account.
	if (app.separateWindowFor(pinned) != primary
		|| app.separateWindowFor(stock) != nullptr
		|| app.separateWindowFor(primary->id()) != primary
		|| &primary->account() != pinned.get()) {
		return failPrerequisite(
			"allowed primary switch kept the window keyed to its old account");
	}
	// The close is synchronous, before any dispatch of the queued update.
	app.closeWindow(primary);
	if (app.separateWindowFor(pinned) != nullptr
		|| app.separateWindowFor(stock) != nullptr
		|| app.separateWindowFor(blank) != blankWindow) {
		return failPrerequisite(
			"closed primary window remained mapped to an account");
	}
	// clang-format off
	closeDispatchesSettled = WaitForDeferredOnlineUpdateDispatchesToSettle(
		stock->session(),
		pinned->session(),
		DeferredOnlineUpdatePhase::CloseSwitch);
	// clang-format on
	phase.restore();
	if (&domain.active() != blank.get()) {
		return failPrerequisite(
			"primary close changed the active blank account");
	}
	const auto stockCloseSwitchDispatches = DeferredOnlineUpdateDispatchDelta(
		stock->session()
			.updates()
			.deferredOnlineUpdateDispatchCountsForRegressionTest(),
		stockCloseSwitchDispatchBaseline);
	const auto pinnedCloseSwitchDispatches = DeferredOnlineUpdateDispatchDelta(
		pinned->session()
			.updates()
			.deferredOnlineUpdateDispatchCountsForRegressionTest(),
		pinnedCloseSwitchDispatchBaseline);
	// clang-format off
	ReportDeferredOnlineUpdateDispatchCounts(
		"after primary close and bounded dispatch drain",
		stockCloseSwitchDispatches,
		pinnedCloseSwitchDispatches);
	// clang-format on
	const auto stockCloseCompletionDispatches
		= DeferredOnlineUpdateDispatchDelta(stockCloseSwitchDispatches,
											stockAfterCloseSwitchDispatches);
	const auto pinnedCloseCompletionDispatches
		= DeferredOnlineUpdateDispatchDelta(pinnedCloseSwitchDispatches,
											pinnedAfterCloseSwitchDispatches);
	// clang-format off
	ReportDeferredOnlineUpdateDispatchCounts(
		"close completion after close switch",
		stockCloseCompletionDispatches,
		pinnedCloseCompletionDispatches);
	// clang-format on
	const auto closeCompletionDispatchCountsMatch
		= stockCloseCompletionDispatches.setupEnqueued == 0
		  && stockCloseCompletionDispatches.setupExecuted == 0
		  && stockCloseCompletionDispatches.closeSwitchEnqueued == 0
		  && stockCloseCompletionDispatches.closeSwitchExecuted == 1
		  && pinnedCloseCompletionDispatches.setupEnqueued == 0
		  && pinnedCloseCompletionDispatches.setupExecuted == 0
		  && pinnedCloseCompletionDispatches.closeSwitchEnqueued == 0
		  && pinnedCloseCompletionDispatches.closeSwitchExecuted == 0;
	const auto closeDispatchCountsMatch
		= stockCloseSwitchDispatches.setupEnqueued == 0
		  && stockCloseSwitchDispatches.setupExecuted == 0
		  && stockCloseSwitchDispatches.closeSwitchEnqueued == 1
		  && stockCloseSwitchDispatches.closeSwitchExecuted == 1
		  && pinnedCloseSwitchDispatches.setupEnqueued == 0
		  && pinnedCloseSwitchDispatches.setupExecuted == 0
		  && pinnedCloseSwitchDispatches.closeSwitchEnqueued == 0
		  && pinnedCloseSwitchDispatches.closeSwitchExecuted == 0;
	// clang-format off
	std::fprintf(
		stderr,
		"Deferred callback attribution: close_phase=%s source=%s\n",
		closeDispatchCountsMatch ? "expected-counts" : "unexpected-counts",
		closeDispatchCountsMatch ? "accounted-for" : "unresolved");
	// clang-format on
	const auto stockCloseSwitchDeferred = OnlineUpdateDelta(
		stock->session().updates().onlineUpdateCountsForRegressionTest(),
		stockBeforeCloseSwitch);
	const auto pinnedCloseSwitchDeferred = OnlineUpdateDelta(
		pinned->session().updates().onlineUpdateCountsForRegressionTest(),
		pinnedBeforeCloseSwitch);
	// clang-format off
	const auto closeSwitchDeferredMatches = ReportSwitchUpdateDeltas(
		"stock-to-pinned close-switch deferred",
		stockCloseSwitchDeferred,
		{0, 1},
		pinnedCloseSwitchDeferred,
		{1, 0});
	// clang-format on
	if (!closeDispatchesSettled || !closeSwitchEnqueuesMatch
		|| !closeCompletionDispatchCountsMatch || !closeDispatchCountsMatch
		|| !closeSwitchDeferredMatches) {
		return failPrerequisite(
			"deferred primary-close update was not delivered once "
			"to the previous session with no pinned-session dispatch");
	}
	pinnedWindow = app.ensureSeparateWindowFor(pinned);
	if (app.separateWindowFor(pinned) != pinnedWindow
		|| &pinnedWindow->account() != pinned.get()) {
		return failPrerequisite(
			"pinned window was not remapped after the primary closed");
	}

	const auto stockWindow = app.ensureSeparateWindowFor(stock);
	Window::Controller *restoredBlockedWindow = nullptr;
	const auto closeWindows = gsl::finally([&] {
		if (stockWindow && app.separateWindowFor(stock) == stockWindow) {
			app.closeWindow(stockWindow);
		}
		if (pinnedWindow && app.separateWindowFor(pinned) == pinnedWindow) {
			app.closeWindow(pinnedWindow);
		}
		if (blankWindow && app.separateWindowFor(blank) == blankWindow) {
			app.closeWindow(blankWindow);
		}
		if (restoredBlockedWindow
			&& app.separateWindowFor(restoredBlockedWindow->id())
				   == restoredBlockedWindow) {
			app.closeWindow(restoredBlockedWindow);
		}
		domain.activate(stock);
	});
	const auto printCapabilities = [](const char *name,
									  const Main::Session &session) {
		std::fprintf(
			stderr, "%s capabilities=%d%d%d%d%d%d%d%d%d%d%d%d%d%d\n", name,
			session.callsSupported(), session.botAppsSupported(),
			session.paidFeaturesSupported(), session.storiesSupported(),
			session.exportSupported(), session.passportSupported(),
			session.aiComposeSupported(), session.serverTranslationSupported(),
			session.sharedFoldersSupported(), session.accountBioEditSupported(),
			session.accountUsernameEditSupported(),
			Main::details::noForwardsSupportedForPeer(session.user()),
			Main::details::chatThemeEditingSupportedForPeer(session.user()),
			Main::details::scheduledMessagesSupportedForPeer(session.user()));
	};
	const auto windowsMatch = [&](const char *stage) {
		const auto stockController = stockWindow->sessionController();
		const auto pinnedController = pinnedWindow->sessionController();
		const auto stockMapped = app.separateWindowFor(stock) == stockWindow;
		const auto pinnedMapped = app.separateWindowFor(pinned) == pinnedWindow;
		const auto stockBound = &stockWindow->account() == stock.get();
		const auto pinnedBound = &pinnedWindow->account() == pinned.get();
		const auto stockSessionMatches
			= stockController
			  && (&stockController->session() == &stock->session());
		const auto pinnedSessionMatches
			= pinnedController
			  && (&pinnedController->session() == &pinned->session());
		const auto stockCapabilitiesMatch
			= stockController
			  && capabilitiesMatch(stockController->session(), true);
		const auto pinnedCapabilitiesMatch
			= pinnedController
			  && capabilitiesMatch(pinnedController->session(), false);
		const auto stockSearchMatches = SettingsSearchMatchesExpected(
			&stock->session(), true, true, true);
		const auto pinnedSearchMatches = SettingsSearchMatchesExpected(
			&pinned->session(), false, false, false);
		const auto stockSearchStillMatches = SettingsSearchMatchesExpected(
			&stock->session(), true, true, true);
		const auto matches = (stockWindow != pinnedWindow) && stockMapped
							 && pinnedMapped && stockBound && pinnedBound
							 && stockSessionMatches && pinnedSessionMatches
							 && stockCapabilitiesMatch
							 && pinnedCapabilitiesMatch && stockSearchMatches
							 && pinnedSearchMatches && stockSearchStillMatches;
		if (!matches) {
			std::fprintf(stderr,
						 "Window/session regression mismatch at %s: "
						 "distinct=%d mapped=%d/%d account=%d/%d "
						 "controller=%d/%d session=%d/%d gates=%d/%d "
						 "search=%d/%d/%d active=%p\n",
						 stage, stockWindow != pinnedWindow, stockMapped,
						 pinnedMapped, stockBound, pinnedBound,
						 stockController != nullptr,
						 pinnedController != nullptr, stockSessionMatches,
						 pinnedSessionMatches, stockCapabilitiesMatch,
						 pinnedCapabilitiesMatch, stockSearchMatches,
						 pinnedSearchMatches, stockSearchStillMatches,
						 static_cast<const void *>(&domain.active()));
			printCapabilities("stock account", stock->session());
			printCapabilities("pinned account", pinned->session());
			if (stockController) {
				printCapabilities("stock window", stockController->session());
			}
			if (pinnedController) {
				printCapabilities("pinned window", pinnedController->session());
			}
		}
		return matches;
	};
	const auto customWebViewOpenIsRefused = [&] {
		const auto controller = pinnedWindow->sessionController();
		if (!controller) {
			return false;
		}
		auto &webView = pinned->session().attachWebView();
		const auto before = ReadWebViewOpenCounters(&pinned->session());
		const auto action = Api::SendAction(
			pinned->session().data().history(pinned->session().user()));
		const auto usernameOpened = webView.openByUsername(
			controller, action, u"regression_bot"_q, QString(), false);
		const auto directOpened = webView.open({
			.bot = pinned->session().user(),
			.context = { .controller = controller },
			.source = InlineBots::WebViewSourceGame{
				.title = u"Regression"_q,
			},
		});
		if (usernameOpened || directOpened) {
			webView.cancel();
			webView.closeAll();
			return false;
		}
		// The refusal is the toast and nothing else, at both switching orders:
		// no resolve, no app request, no instance, no activation.
		const auto refused = WebViewOpenDeltaMatches(
			"custom open at an activation order", before,
			ReadWebViewOpenCounters(&pinned->session()), 2, 0, 0, 0, 0);
		if (!refused) {
			std::fprintf(
				stderr,
				"Custom webview open at this activation order: username=%d "
				"direct=%d\n",
				usernameOpened, directOpened);
		}
		return refused;
	};
	const auto activateAndCheck = [&](bool customFirst) {
		const auto first = customFirst ? pinned : stock;
		const auto second = customFirst ? stock : pinned;
		ReportCallRegressionCheckpoint("account activation begin");
		domain.activate(first);
		ReportCallRegressionCheckpoint("first account activated");
		const auto firstWindow = app.separateWindowFor(first);
		const auto firstActive = &domain.active() == first.get();
		const auto firstWindowReady = firstWindow && firstActive;
		const auto firstCapabilities
			= capabilitiesMatch(first->session(), !customFirst);
		const auto firstWindows
			= firstWindowReady
			  && windowsMatch(customFirst ? "custom account first activation"
										  : "stock account first activation");
		const auto firstCallStart = firstWindowReady
									&& RunOutgoingStartSelectionRegression(
										first, firstWindow, !customFirst);
		const auto firstCustomWebViewRefused
			= firstWindowReady && customWebViewOpenIsRefused();
		const auto stockMenuController = stockWindow->sessionController();
		const auto pinnedMenuController = pinnedWindow->sessionController();
		const auto firstBoostMenusMatch
			= firstWindowReady && stockMenuController && pinnedMenuController
			  && RunBoostMenuVisibilityRegression(
				  stockMenuController, true,
				  customFirst ? "stock while custom is active"
							  : "stock while stock is active")
			  && RunBoostMenuVisibilityRegression(
				  pinnedMenuController, false,
				  customFirst ? "custom while custom is active"
							  : "custom while stock is active")
			  && RunStoryControlsVisibilityRegression(
				  stockMenuController, true,
				  customFirst ? "stock while custom is active"
							  : "stock while stock is active")
			  && RunStoryControlsVisibilityRegression(
				  pinnedMenuController, false,
				  customFirst ? "custom while custom is active"
							  : "custom while stock is active");
		if (!firstActive || !firstCapabilities || !firstWindows
			|| !firstCallStart || !firstCustomWebViewRefused
			|| !firstBoostMenusMatch) {
			std::fprintf(stderr,
						 "First activation mismatch: customFirst=%d active=%d "
						 "window=%d capabilities=%d windows=%d "
						 "call-start=%d "
						 "webview-refused=%d boost-menus=%d\n",
						 customFirst, firstActive, firstWindowReady,
						 firstCapabilities, firstWindows, firstCallStart,
						 firstCustomWebViewRefused, firstBoostMenusMatch);
			if (!firstCapabilities) {
				printCapabilities(customFirst ? "pinned first" : "stock first",
								  first->session());
			}
			return false;
		}
		if (!customFirst) {
			Export::Manager manager;
			Export::View::PanelController *stockExportPanel = nullptr;
			auto panelLifetime = rpl::lifetime();
			manager.currentView()
				| rpl::on_next(
					[&](Export::View::PanelController *view) {
						if (view && &view->session() == &stock->session()) {
							stockExportPanel = view;
						}
					},
					panelLifetime);
			manager.start(&stock->session());
			const auto stockExportInProgress
				= manager.inProgress(&stock->session());
			const auto stockExportPanelVisible
				= stockExportPanel && WaitForRegressionCondition([&] {
					  return stockExportPanel->panelVisibleForRegressionTest();
				  });
			if (!stockExportInProgress || !stockExportPanel
				|| !stockExportPanelVisible) {
				// clang-format off
				std::fprintf(
					stderr,
					"Stock export panel start mismatch: in_progress=%d "
					"panel=%d visible=%d\n",
					stockExportInProgress,
					stockExportPanel != nullptr,
					stockExportPanelVisible);
				// clang-format on
				return false;
			}
			stockExportPanel->hidePanelForRegressionTest();
			if (stockExportPanel->panelVisibleForRegressionTest()) {
				// clang-format off
				std::fprintf(
					stderr,
					"Stock export panel remained visible after hide.\n");
				// clang-format on
				return false;
			}
			const auto pinnedSessionController
				= pinnedWindow->sessionController();
			if (!pinnedSessionController) {
				// clang-format off
				std::fprintf(
					stderr,
					"Pinned window controller missing during export check.\n");
				// clang-format on
				return false;
			}
			const auto exportStarts = Export::ExportStartsForRegressionTest();
			const auto refuseCustomStart = [&](auto start) {
				const auto refusalCalls
					= pinnedSessionController
						  ->featureUnavailableOnServerToastCallsForRegressionTest();
				start();
				QCoreApplication::processEvents();
				return manager.inProgress(&stock->session())
					   && !manager.inProgress(&pinned->session())
					   && &domain.active() == first.get() && stockExportPanel
					   && !stockExportPanel->panelVisibleForRegressionTest()
					   && pinnedSessionController
								  ->featureUnavailableOnServerToastCallsForRegressionTest()
							  == refusalCalls + 1
					   && Export::ExportStartsForRegressionTest()
							  == exportStarts;
			};
			const auto peerRefused
				= refuseCustomStart([&] { manager.start(pinnedUserPeer); });
			const auto topicRefused = refuseCustomStart([&] {
				manager.startTopic(pinnedUserPeer, MsgId(1), QString());
			});
			const auto sessionRefused
				= refuseCustomStart([&] { manager.start(&pinned->session()); });
			if (!peerRefused || !topicRefused || !sessionRefused) {
				std::fprintf(
					stderr,
					"custom export start bypassed the stock panel refusal\n");
				return false;
			}
			const auto stockSessionController
				= stockWindow->sessionController();
			if (!stockSessionController) {
				// clang-format off
				std::fprintf(
					stderr,
					"Stock window controller missing during export check.\n");
				// clang-format on
				return false;
			}
			const auto stockRefusalCalls
				= stockSessionController
					  ->featureUnavailableOnServerToastCallsForRegressionTest();
			const auto activeBeforeNoWindowRefusal = &domain.active();
			app.closeWindow(pinnedWindow);
			const auto pinnedWindowMappedAfterClose
				= app.separateWindowFor(pinned) != nullptr;
			const auto pinnedSessionHasWindowsAfterClose
				= !pinned->session().windows().empty();
			const auto activeUnchangedAfterClose
				= &domain.active() == activeBeforeNoWindowRefusal;
			if (pinnedWindowMappedAfterClose
				|| pinnedSessionHasWindowsAfterClose
				|| !activeUnchangedAfterClose) {
				// clang-format off
				std::fprintf(
					stderr,
					"Pinned window close mismatch: mapped=%d has_windows=%d "
					"active_unchanged=%d\n",
					pinnedWindowMappedAfterClose,
					pinnedSessionHasWindowsAfterClose,
					activeUnchangedAfterClose);
				// clang-format on
				return false;
			}
			manager.start(&pinned->session(), MTP_inputPeerEmpty(),
						  stockSessionController);
			QCoreApplication::processEvents();
			const auto noWindowRefused
				= manager.inProgress(&stock->session())
				  && !manager.inProgress(&pinned->session())
				  && &domain.active() == activeBeforeNoWindowRefusal
				  && stockExportPanel
				  && !stockExportPanel->panelVisibleForRegressionTest()
				  && stockSessionController
							 ->featureUnavailableOnServerToastCallsForRegressionTest()
						 == stockRefusalCalls + 1
				  && Export::ExportStartsForRegressionTest() == exportStarts;
			pinnedWindow = app.ensureSeparateWindowFor(pinned);
			if (!noWindowRefused) {
				std::fprintf(
					stderr,
					"export refusal mishandled a session without a window\n");
				return false;
			}
		} else {
			Export::Manager manager;
			manager.start(pinnedUserPeer);
			const auto customExportInProgress = manager.inProgress();
			const auto activeUnchanged = &domain.active() == first.get();
			if (customExportInProgress || !activeUnchanged) {
				// clang-format off
				std::fprintf(
					stderr,
					"Custom export start mismatch: in_progress=%d "
					"active_unchanged=%d\n",
					customExportInProgress,
					activeUnchanged);
				// clang-format on
				return false;
			}
		}
		domain.activate(second);
		ReportCallRegressionCheckpoint("second account activated");
		const auto secondWindow = app.separateWindowFor(second);
		const auto secondActive = &domain.active() == second.get();
		const auto secondWindowReady = secondWindow && secondActive;
		const auto secondStockMenuController = stockWindow->sessionController();
		const auto secondPinnedMenuController
			= pinnedWindow->sessionController();
		const auto secondCapabilities
			= capabilitiesMatch(second->session(), customFirst);
		const auto secondWindows
			= secondWindowReady
			  && windowsMatch(customFirst ? "stock account second activation"
										  : "custom account second activation");
		const auto secondCallStart = secondWindowReady
									 && RunOutgoingStartSelectionRegression(
										 second, secondWindow, customFirst);
		const auto secondCustomWebViewRefused
			= secondWindowReady && customWebViewOpenIsRefused();
		const auto secondBoostMenusMatch
			= secondWindowReady && secondStockMenuController
			  && secondPinnedMenuController
			  && RunBoostMenuVisibilityRegression(
				  secondStockMenuController, true,
				  customFirst ? "stock while stock is active"
							  : "stock while custom is active")
			  && RunBoostMenuVisibilityRegression(
				  secondPinnedMenuController, false,
				  customFirst ? "custom while stock is active"
							  : "custom while custom is active")
			  && RunStoryControlsVisibilityRegression(
				  secondStockMenuController, true,
				  customFirst ? "stock while stock is active"
							  : "stock while custom is active")
			  && RunStoryControlsVisibilityRegression(
				  secondPinnedMenuController, false,
				  customFirst ? "custom while stock is active"
							  : "custom while custom is active");
		if (!secondActive || !secondCapabilities || !secondWindows
			|| !secondCallStart || !secondCustomWebViewRefused
			|| !secondBoostMenusMatch) {
			std::fprintf(stderr,
						 "Second activation mismatch: customFirst=%d active=%d "
						 "window=%d capabilities=%d windows=%d "
						 "call-start=%d "
						 "webview-refused=%d boost-menus=%d\n",
						 customFirst, secondActive, secondWindowReady,
						 secondCapabilities, secondWindows, secondCallStart,
						 secondCustomWebViewRefused, secondBoostMenusMatch);
			if (!secondCapabilities) {
				printCapabilities(customFirst ? "stock second"
											  : "pinned second",
								  second->session());
			}
			return false;
		}
		const auto stockUiController = stockWindow->sessionController();
		const auto customUiController = pinnedWindow->sessionController();
		if (!stockUiController || !customUiController
			|| !RunChatFeatureMenusLifecycleRegression(
				stockUiController, customUiController,
				customFirst ? u"custom-first"_q : u"stock-first"_q)) {
			return false;
		}
		return true;
	};
	if (!stockWindow || !pinnedWindow) {
		std::fprintf(
			stderr, "Separate window construction failed: stock=%p pinned=%p\n",
			static_cast<const void *>(stockWindow),
			static_cast<const void *>(pinnedWindow));
		return failPrerequisite(
			"session feature capabilities crossed account or window "
			"boundaries");
	}
	pinned->session().data().processUsers(MTP_vector<MTPUser>({
		RegressionUser(UserId(2), false, u"2"_q),
	}));
	const auto stockUser = stock->session().data().userLoaded(UserId(2));
	if (!stockUser) {
		return failPrerequisite(
			"stock call-start regression user was not loaded");
	}
	auto &calls = app.calls();
	const auto stockCall
		= CallsInstanceRegressionAccess::InstallStockCall(&calls, stockUser);
	if (!stockCall) {
		return failPrerequisite(
			"could not install a live stock call for refusal regressions");
	}
	const auto removeStockCall = gsl::finally([&] {
		CallsInstanceRegressionAccess::RemoveStockCall(&calls, stockCall);
	});
	const auto stockDcOptions = stock->mtp().dcOptions().serialize();
	const auto pinnedDcOptions = pinned->mtp().dcOptions().serialize();
	auto pinnedController = pinnedWindow->sessionController();
	auto stockController = stockWindow->sessionController();
	if (!pinnedController || !stockController
		|| (&pinnedController->session() != &pinned->session())
		|| (&stockController->session() != &stock->session())) {
		return failPrerequisite(
			"test windows lost their owning sessions before folder smoke "
			"tests");
	}
	ReportCallRegressionCheckpoint("call start fixtures ready");
	nativeLifecycleResults->Report("chat-participants-prerequisites", true);
	nativeLifecycleResults->StartCase("main-dc-reconnect-private-message");
	const auto reconnectDifferencePassed
		= RunMainDcReconnectDifferenceUnreadRegression(pinned)
		  && !shouldInjectFailure("main-dc-reconnect-private-message");
	nativeLifecycleResults->Report("main-dc-reconnect-private-message",
								   reconnectDifferencePassed);
	nativeLifecycleResults->StartCase("call-session-fixtures");
	nativeLifecycleResults->Report("call-session-fixtures", true);
	nativeLifecycleResults->StartCase("calls-instance-start");
	const auto stockCallStartPassed
		= RunCallsInstanceStartRegression(stock, stockWindow, stockCall, true);
	const auto pinnedCallStartPassed = RunCallsInstanceStartRegression(
		pinned, pinnedWindow, stockCall, false);
	const auto callsInstanceStartPassed
		= stockCallStartPassed && pinnedCallStartPassed
		  && !shouldInjectFailure("calls-instance-start");
	nativeLifecycleResults->Report("calls-instance-start",
								   callsInstanceStartPassed);
	nativeLifecycleResults->StartCase("stock-incoming-call-answer");
	const auto stockIncomingCallAnswerPassed
		= RunIncomingCallAnswerRegression(stock, true)
		  && !shouldInjectFailure("stock-incoming-call-answer");
	nativeLifecycleResults->Report("stock-incoming-call-answer",
								   stockIncomingCallAnswerPassed);
	nativeLifecycleResults->StartCase("pinned-incoming-call-answer");
	const auto pinnedIncomingCallAnswerPassed
		= RunIncomingCallAnswerRegression(pinned, false)
		  && !shouldInjectFailure("pinned-incoming-call-answer");
	nativeLifecycleResults->Report("pinned-incoming-call-answer",
								   pinnedIncomingCallAnswerPassed);
	ReportCallRegressionCheckpoint("stock and pinned call starts complete");
	nativeLifecycleResults->StartCase("stock-blocked-call-policy");
	stock->mtp().dcOptions().constructBlocked();
	const auto stockBlockedCallStartPassed
		= !stock->local().hasStoredCustomServer()
		  && stock->mtp().dcOptions().blocked()
		  && RunCallsInstanceStartRegression(stock, stockWindow, stockCall,
											 false);
	const auto stockBlockedChannelLinkPassed
		= RunChannelCallLinkRegression(stock, stockWindow);
	ReportCallRegressionCheckpoint("blocked stock starts complete");
	stock->mtp().dcOptions().constructUnenrolled();
	const auto stockOptionsRestored
		= stock->mtp().dcOptions().constructFromSerialized(stockDcOptions);
	nativeLifecycleResults->Report(
		"stock-blocked-call-policy",
		stockBlockedCallStartPassed && stockBlockedChannelLinkPassed
			&& stockOptionsRestored
			&& !shouldInjectFailure("stock-blocked-call-policy"));
	if (!stockOptionsRestored) {
		nativeLifecycleResults->SkipUnreported(
			"dependency-stock-blocked-call-policy");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		return FailChatParticipantsRegression(
			"could not restore stock DC options after blocked-call regression");
	}
	nativeLifecycleResults->StartCase("pinned-blocked-call-policy");
	pinned->mtp().dcOptions().constructBlocked();
	const auto pinnedBlockedCallStartPassed
		= pinned->local().hasStoredCustomServer()
		  && pinned->mtp().dcOptions().blocked()
		  && !pinned->mtp().dcOptions().hasCustomServer()
		  && RunCallsInstanceStartRegression(pinned, pinnedWindow, stockCall,
											 false);
	const auto pinnedBlockedChannelLinkPassed
		= RunChannelCallLinkRegression(pinned, pinnedWindow);
	ReportCallRegressionCheckpoint("blocked pinned starts complete");
	pinned->mtp().dcOptions().constructUnenrolled();
	const auto pinnedOptionsRestored
		= pinned->mtp().dcOptions().constructFromSerialized(pinnedDcOptions);
	nativeLifecycleResults->Report(
		"pinned-blocked-call-policy",
		pinnedBlockedCallStartPassed && pinnedBlockedChannelLinkPassed
			&& pinnedOptionsRestored
			&& !shouldInjectFailure("pinned-blocked-call-policy"));
	if (!pinnedOptionsRestored) {
		nativeLifecycleResults->SkipUnreported(
			"dependency-pinned-blocked-call-policy");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		return FailChatParticipantsRegression(
			"could not restore pinned DC options after blocked-call "
			"regression");
	}
	nativeLifecycleResults->StartCase("conference-link-call-preservation");
	const auto conferenceLinkCallPreserved
		= RunConferenceLinkPreservesStockCallRegression(pinned, pinnedWindow,
														stockCall)
		  && !shouldInjectFailure("conference-link-call-preservation");
	nativeLifecycleResults->Report("conference-link-call-preservation",
								   conferenceLinkCallPreserved);
	ReportCallRegressionCheckpoint("conference preservation complete");
	CallsInstanceRegressionAccess::RemoveStockCall(&calls, stockCall);
	nativeLifecycleResults->StartCase("call-links-and-settings");
	const auto callLinksAndSettingsPassed
		= RunCallLinkAndSettingsRegression(pinned, pinnedWindow);
	const auto settingsLayerClosed = !pinnedWindow->isLayerShown();
	nativeLifecycleResults->Report(
		"call-links-and-settings",
		callLinksAndSettingsPassed && settingsLayerClosed
			&& !shouldInjectFailure("call-links-and-settings"));
	ReportCallRegressionCheckpoint("call links and settings complete");
	nativeLifecycleResults->StartCase("settings-search");
	const auto settingsSearchMatches
		= SettingsSearchMatchesExpected(&stock->session(), true, true, true)
		  && SettingsSearchMatchesExpected(&pinned->session(), false, false,
										   false)
		  && SettingsSearchMatchesExpected(&stock->session(), true, true, true)
		  && !shouldInjectFailure("settings-search");
	nativeLifecycleResults->Report("settings-search", settingsSearchMatches);
	nativeLifecycleResults->StartCase("session-window-lifecycle");
	const auto initialWindowsMatch = windowsMatch("initial separate windows");
	const auto stockFirstActivationPassed = activateAndCheck(false);
	const auto pinnedFirstActivationPassed = activateAndCheck(true);
	const auto windowLifecyclePassed = initialWindowsMatch
									   && stockFirstActivationPassed
									   && pinnedFirstActivationPassed;
	nativeLifecycleResults->Report("session-window-lifecycle",
								   windowLifecyclePassed);
	if (!windowLifecyclePassed) {
		std::fprintf(stderr,
					 "Chat participants regression failed: session feature "
					 "capabilities crossed account or window boundaries\n");
	}
	pinnedController = pinnedWindow->sessionController();
	stockController = stockWindow->sessionController();
	nativeLifecycleResults->StartCase("admin-window-fixtures");
	const auto adminWindowFixturesPassed
		= pinnedController && stockController
		  && (&pinnedController->session() == &pinned->session())
		  && (&stockController->session() == &stock->session());
	nativeLifecycleResults->Report("admin-window-fixtures",
								   adminWindowFixturesPassed);
	if (!adminWindowFixturesPassed) {
		nativeLifecycleResults->SkipUnreported(
			"dependency-admin-window-fixtures");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		return FailChatParticipantsRegression(
			"test windows lost their owning sessions after activation checks");
	}
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	nativeLifecycleResults->StartCase("translation-controls");
	const auto translationControlsPassed
		= !shouldInjectFailure("translation-controls")
		  && RunTranslationControlsLifecycleRegression(stockController,
													   pinnedController);
	nativeLifecycleResults->Report("translation-controls",
								   translationControlsPassed);
	stockController->hideLayer(anim::type::instant);
	pinnedController->hideLayer(anim::type::instant);
	nativeLifecycleResults->StartCase("pinned-peer-photo-removal-lifecycle");
	const auto pinnedPeerPhotoRemovalLifecyclePassed
		= !shouldInjectFailure("pinned-peer-photo-removal-lifecycle")
		  && RunPeerPhotoRemovalLifecycleRegression(pinnedController);
	nativeLifecycleResults->Report("pinned-peer-photo-removal-lifecycle",
								   pinnedPeerPhotoRemovalLifecyclePassed);
	nativeLifecycleResults->StartCase("stock-peer-photo-upload-lifecycle");
	const auto stockPeerPhotoUploadLifecyclePassed
		= !shouldInjectFailure("stock-peer-photo-upload-lifecycle")
		  && RunPeerPhotoUploadLifecycleRegression(stockController, false);
	nativeLifecycleResults->Report("stock-peer-photo-upload-lifecycle",
								   stockPeerPhotoUploadLifecyclePassed);
	nativeLifecycleResults->StartCase("pinned-peer-photo-upload-lifecycle");
	const auto pinnedPeerPhotoUploadLifecyclePassed
		= !shouldInjectFailure("pinned-peer-photo-upload-lifecycle")
		  && RunPeerPhotoUploadLifecycleRegression(pinnedController, true);
	nativeLifecycleResults->Report("pinned-peer-photo-upload-lifecycle",
								   pinnedPeerPhotoUploadLifecyclePassed);
	pinnedController->hideLayer(anim::type::instant);
	stockController->hideLayer(anim::type::instant);
	nativeLifecycleResults->StartCase("pinned-created-group-photo-lifecycle");
	const auto pinnedCreatedGroupPhotoPassed
		= !shouldInjectFailure("pinned-created-group-photo-lifecycle")
		  && RunCreatedGroupPhotoUploadRegression(pinnedController);
	nativeLifecycleResults->Report("pinned-created-group-photo-lifecycle",
								   pinnedCreatedGroupPhotoPassed);
	pinnedController->hideLayer(anim::type::instant);
	nativeLifecycleResults->StartCase("manage-controls");
	const auto manageControlsPassed = RunManageControlsLifecycleRegression(
		stockController, pinnedController);
	nativeLifecycleResults->Report("manage-controls", manageControlsPassed);
	stockController->hideLayer(anim::type::instant);
	pinnedController->hideLayer(anim::type::instant);
	nativeLifecycleResults->StartCase("boost-entry-paths");
	const auto activeWindowBeforeBoost = app.activeWindow();
	const auto boostBlocked = domain.add(MTP::Environment::Production);
	boostBlocked->mtp().stopForServerEnrollment();
	const auto boostWindow = app.ensureSeparateWindowFor(boostBlocked);
	boostBlocked->setSessionUserId(selfId);
	auto boostEntryPassed = false;
	if (boostWindow && app.separateWindowFor(boostBlocked) == boostWindow
		&& boostBlocked->createSession(
			RegressionUser(selfId, true, QString()),
			std::make_unique<Main::SessionSettings>())) {
		boostBlocked->mtp().dcOptions().constructBlocked();
		const auto boostController
			= boostWindow->sessionController()
				  ? boostWindow->sessionController()
				  : boostBlocked->session().tryResolveWindow();
		if (boostController && boostBlocked->mtp().dcOptions().blocked()
			&& !boostBlocked->mtp().dcOptions().hasCustomServer()) {
			boostEntryPassed = RunBoostEntryPathRefusalRegression(
				app, stock, pinned, boostBlocked, stockController,
				pinnedController, boostController);
		} else {
			std::fprintf(stderr, "Boost entry regression: blocked fixture "
								 "could not be prepared.\n");
		}
		boostBlocked->forcedLogOut();
	} else {
		std::fprintf(
			stderr,
			"Boost entry regression: could not create the blocked fixture.\n");
		if (boostWindow && app.separateWindowFor(boostBlocked) == boostWindow) {
			app.closeWindow(boostWindow);
		}
	}
	if (activeWindowBeforeBoost) {
		activeWindowBeforeBoost->activate();
	}
	nativeLifecycleResults->Report(
		"boost-entry-paths",
		boostEntryPassed && !shouldInjectFailure("boost-entry-paths"));
#endif
	const auto activeWindowBeforeBlockedFixture = app.activeWindow();
	const auto restoredBlocked = domain.add(MTP::Environment::Production);
	restoredBlocked->mtp().stopForServerEnrollment();
	const auto restoredBlockedIsDistinct
		= (restoredBlocked.get() != stock.get())
		  && (restoredBlocked.get() != pinned.get())
		  && (restoredBlocked.get() != blank.get());
	const auto restoredBlockedHasNoSession = !restoredBlocked->sessionExists();
	const auto restoredBlockedHasNoStoredCustom
		= !restoredBlocked->local().hasStoredCustomServer();
	const auto restoredBlockedPinStateKnown
		= !restoredBlocked->local().customServerPinUnknown();
	const auto restoredBlockedInitialStateReady
		= restoredBlockedIsDistinct && restoredBlockedHasNoSession
		  && restoredBlockedHasNoStoredCustom && restoredBlockedPinStateKnown;
	auto restoredBlockedAuthorizationFailureWritten = false;
	if (restoredBlockedInitialStateReady) {
		restoredBlocked->mtp().dcOptions().constructBlocked();
		restoredBlockedAuthorizationFailureWritten
			= restoredBlocked->local().writeMtpAuthorizationFailure();
	}
	const auto restoredBlockedIsBlocked
		= restoredBlocked->mtp().config().blocked();
	const auto restoredBlockedHasNoCustomConfig
		= !restoredBlocked->mtp().dcOptions().hasCustomServer();
	const auto restoredBlockedAuthorizationFailed
		= restoredBlocked->local().mtpAuthorizationWriteFailed();
	const auto restoredBlockedNetworkAllowed
		= restoredBlocked->mtp().isServerEnrollmentNetworkAllowed();
	auto restoredBlockedFixtureReady
		= restoredBlockedInitialStateReady
		  && restoredBlockedAuthorizationFailureWritten
		  && restoredBlockedIsBlocked && restoredBlockedHasNoCustomConfig
		  && restoredBlockedHasNoStoredCustom && restoredBlockedPinStateKnown
		  && restoredBlockedAuthorizationFailed
		  && !restoredBlockedNetworkAllowed;
	if (!restoredBlockedFixtureReady) {
		std::fprintf(stderr,
					 "Settings deep link restored-blocked fixture checks: "
					 "distinct=%d marker_written=%d no_session=%d blocked=%d "
					 "custom=%d stored_custom=%d pin_unknown=%d "
					 "auth_failed=%d network_allowed=%d.\n",
					 restoredBlockedIsDistinct,
					 restoredBlockedAuthorizationFailureWritten,
					 restoredBlockedHasNoSession, restoredBlockedIsBlocked,
					 !restoredBlockedHasNoCustomConfig,
					 !restoredBlockedHasNoStoredCustom,
					 !restoredBlockedPinStateKnown,
					 restoredBlockedAuthorizationFailed,
					 restoredBlocked->mtp().isServerEnrollmentNetworkAllowed());
	}
	restoredBlockedWindow = app.ensureSeparateWindowFor(restoredBlocked);
	const auto restoredBlockedLifetime = base::make_weak(restoredBlocked.get());
	const auto restoredBlockedWindowReady
		= restoredBlockedWindow
		  && app.separateWindowFor(restoredBlocked) == restoredBlockedWindow
		  && (&restoredBlockedWindow->account() == restoredBlocked.get());
	restoredBlockedFixtureReady
		= restoredBlockedFixtureReady && restoredBlockedWindowReady;
	if (!restoredBlockedFixtureReady) {
		std::fprintf(stderr,
					 "Mini-app open regression: restored blocked fixture could "
					 "not be prepared: window=%d.\n",
					 restoredBlockedWindowReady);
	}
	auto blankController
		= PrepareBlockedWithoutPinMiniAppFixture(blank, selfId, blankWindow);
	const auto blankFixtureReady = (blankController != nullptr);
	const auto blankLifetime = base::make_weak(blank.get());
	const auto cleanupBlank = gsl::finally([blankLifetime] {
		if (const auto strong = blankLifetime.get()) {
			if (strong->sessionExists()) {
				strong->forcedLogOut();
			}
		}
	});
	if (activeWindowBeforeBlockedFixture) {
		activeWindowBeforeBlockedFixture->activate();
	}
	nativeLifecycleResults->StartCase("passport-link-refusal");
	const auto passportRegressionPassed
		= blankFixtureReady
		  && RunPassportLinkRefusalRegression(app, domain, stock, pinned, blank,
											  stockWindow, pinnedWindow,
											  blankWindow);
	nativeLifecycleResults->Report("passport-link-refusal",
								   passportRegressionPassed);
	nativeLifecycleResults->StartCase("mini-app-open");
	const auto miniAppRegressionPassed
		= restoredBlockedFixtureReady && blankFixtureReady
		  && RunMiniAppOpenRefusalRegression(
			  app, selfId, stock, pinned, blank,
			  not_null<Window::SessionController *>(blankController),
			  stockWindow, pinnedWindow);
	if (!miniAppRegressionPassed) {
		std::fprintf(stderr, "Chat participants regression failed: %s\n",
					 "mini-app open refusal was not observable on the owning "
					 "session");
	}
	const auto restoredBlockedLifetimeAlive
		= restoredBlockedLifetime.get() == restoredBlocked.get();
	const auto restoredBlockedWindowMapped
		= restoredBlockedLifetimeAlive
		  && app.separateWindowFor(restoredBlocked) == restoredBlockedWindow;
	if (!restoredBlockedLifetimeAlive || !restoredBlockedWindowMapped) {
		std::fprintf(
			stderr,
			"Mini-app open regression: restored blocked fixture lifetime "
			"failed: alive=%d window=%d.\n",
			restoredBlockedLifetimeAlive, restoredBlockedWindowMapped);
	}
	const auto miniAppPassed = miniAppRegressionPassed
							   && restoredBlockedLifetimeAlive
							   && restoredBlockedWindowMapped;
	nativeLifecycleResults->Report("mini-app-open", miniAppPassed);
	if (blankFixtureReady) {
		nativeLifecycleResults->StartCase("messages-privacy");
		const auto stockMessagesPrivacyPassed = RunMessagesPrivacyBoxRegression(
			stockController, selfId, true, "stock");
		const auto customMessagesPrivacyPassed
			= RunMessagesPrivacyBoxRegression(pinnedController, selfId, false,
											  "custom");
		const auto blockedMessagesPrivacyPassed
			= RunMessagesPrivacyBoxRegression(blankController, selfId, false,
											  "blocked");
		const auto restoredStockMessagesPrivacyPassed
			= RunMessagesPrivacyBoxRegression(stockController, selfId, true,
											  "stock after custom");
		nativeLifecycleResults->Report(
			"messages-privacy", stockMessagesPrivacyPassed
									&& customMessagesPrivacyPassed
									&& blockedMessagesPrivacyPassed
									&& restoredStockMessagesPrivacyPassed);

		nativeLifecycleResults->StartCase("paid-link");
		const auto paidLinkPassed = RunPaidLinkRefusalRegression(
			app, stockController, pinnedController, blankController);
		nativeLifecycleResults->Report("paid-link", paidLinkPassed);

		{
			nativeLifecycleResults->StartCase("boost-story-menus");
			auto &accountDomain = app.domain();
			const auto activeAccount = &accountDomain.active();
			const auto restoreActiveAccount
				= gsl::finally([&] { accountDomain.activate(activeAccount); });
			accountDomain.activate(stock);
			const auto stockBoostWhileBlockedAvailable
				= RunBoostMenuVisibilityRegression(
					stockController, true,
					"stock with blocked account available");
			const auto blockedBoostWhileStockActive
				= RunBoostMenuVisibilityRegression(
					blankController, false, "blocked while stock is active");
			const auto stockStoriesWhileBlockedAvailable
				= RunStoryControlsVisibilityRegression(
					stockController, true,
					"stock with blocked account available");
			const auto blockedStoriesWhileStockActive
				= RunStoryControlsVisibilityRegression(
					blankController, false, "blocked while stock is active");
			accountDomain.activate(blank);
			const auto blockedBoostWithStockAvailable
				= RunBoostMenuVisibilityRegression(
					blankController, false,
					"blocked with stock account available");
			const auto stockBoostWhileBlockedActive
				= RunBoostMenuVisibilityRegression(
					stockController, true, "stock while blocked is active");
			const auto blockedStoriesWithStockAvailable
				= RunStoryControlsVisibilityRegression(
					blankController, false,
					"blocked with stock account available");
			const auto stockStoriesWhileBlockedActive
				= RunStoryControlsVisibilityRegression(
					stockController, true, "stock while blocked is active");
			const auto boostStoryMenusPassed
				= stockBoostWhileBlockedAvailable
				  && blockedBoostWhileStockActive
				  && stockStoriesWhileBlockedAvailable
				  && blockedStoriesWhileStockActive
				  && blockedBoostWithStockAvailable
				  && stockBoostWhileBlockedActive
				  && blockedStoriesWithStockAvailable
				  && stockStoriesWhileBlockedActive;
			nativeLifecycleResults->Report("boost-story-menus",
										   boostStoryMenusPassed);
		}

		if (restoredBlockedFixtureReady) {
			nativeLifecycleResults->StartCase("settings-deep-link");
			const auto settingsDeepLinkPassed
				= RunSettingsDeepLinkRefusalRegression(
					app, stock, pinned, blank, restoredBlocked, stockController,
					pinnedController, blankController);
			const auto expiredSettingsTargetPassed
				= RunExpiredSettingsDeepLinkTargetRegression(
					app, blank, blankWindow, stockController);
			nativeLifecycleResults->Report("settings-deep-link",
										   settingsDeepLinkPassed
											   && expiredSettingsTargetPassed);
		} else {
			nativeLifecycleResults->Skip(
				"settings-deep-link", "restored-blocked-fixture-unavailable");
		}
	} else {
		for (const auto name : {
				 "settings-deep-link",
				 "messages-privacy",
				 "paid-link",
				 "boost-story-menus",
			 }) {
			nativeLifecycleResults->Skip(name,
										 "blocked-session-fixture-unavailable");
		}
	}
	if (restoredBlockedWindow
		&& app.separateWindowFor(restoredBlockedWindow->id())
			   == restoredBlockedWindow) {
		app.closeWindow(restoredBlockedWindow);
		restoredBlockedWindow = nullptr;
	}
	nativeLifecycleResults->StartCase("chatlist-invite-check");
	Api::CheckFilterInvite(pinnedController, u"regression-slug"_q);
	const auto inviteCheckRefused
		= !pinnedController->session()
			   .api()
			   .checkFilterInviteRequestPendingForRegressionTest();
	nativeLifecycleResults->Report("chatlist-invite-check", inviteCheckRefused);
	ReportCallRegressionCheckpoint("account activation regressions complete");
	RunAuthenticatedCacheSymlinkCases(domain, fixtures, pinned, pinnedCachePath,
									  pinnedMediaCachePath,
									  nativeLifecycleResults);
	nativeLifecycleResults->StartCase("pinned-chat-participants");
	const auto pinnedChat = pinned->session().data().chat(chatId);
	const auto pinnedPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*pinnedChat));
	pinned->session().api().processFullPeer(
		pinnedPeer, RegressionChatFullReply(chatId, 1, QString(), UserId(2)));
	const auto pinnedParticipantsPassed
		= pinned->session().user()->isLoaded()
		  && HasExpectedParticipants(pinnedChat, UserId(2));
	nativeLifecycleResults->Report("pinned-chat-participants",
								   pinnedParticipantsPassed);
	nativeLifecycleResults->StartCase("folder-crud");
	const auto stockFolderCrudPassed
		= Settings::RunFoldersCrudRegressionForTest(
			stockController, pinnedController,
			stock->session().data().history(stockPeer),
			Settings::FolderCrudRegressionSide::Stock);
	const auto pinnedFolderCrudPassed
		= Settings::RunFoldersCrudRegressionForTest(
			pinnedController, stockController,
			pinned->session().data().history(pinnedPeer),
			Settings::FolderCrudRegressionSide::Pinned);
	const auto folderCrudPassed = stockFolderCrudPassed
								  && pinnedFolderCrudPassed
								  && !shouldInjectFailure("folder-crud");
	nativeLifecycleResults->Report("folder-crud", folderCrudPassed);
	if (!folderCrudPassed) {
		std::fprintf(
			stderr,
			"Chat participants regression failed: ordinary folder "
			"create, rename, save, or remove did not stay in its owning "
			"session\n");
	}
#ifdef TDESKTOP_LIFECYCLE_REGRESSION
	nativeLifecycleResults->StartCase("bio-editor-target");
	const auto stockBioEditorTarget
		= Settings::InformationBioEditorTargetPresentForRegressionTest(
			stockController);
	const auto pinnedBioEditorTarget
		= Settings::InformationBioEditorTargetPresentForRegressionTest(
			pinnedController);
	const auto bioEditorTargetPassed
		= stockBioEditorTarget && !pinnedBioEditorTarget;
	recordChatCase("bio-editor-target", bioEditorTargetPassed,
				   "bio editor target did not follow account support");
#else
	nativeLifecycleResults->Skip("bio-editor-target",
								 "lifecycle-regression-disabled");
#endif
	nativeLifecycleResults->StartCase("admin-session-identities");
	const auto stockSelf = stock->session().user();
	const auto customSelf = pinned->session().user();
	const auto adminIdentityFailureInjected
		= shouldInjectFailure("admin-session-identities");
	const auto adminSessionIdentitiesMatch
		= stockSelf != customSelf && stockSelf->id == customSelf->id
		  && &stockSelf->session() == &stock->session()
		  && &customSelf->session() == &pinned->session()
		  && !adminIdentityFailureInjected;
	recordChatCase(
		"admin-session-identities", adminSessionIdentitiesMatch,
		adminIdentityFailureInjected
			? "injected admin-session identity failure"
			: "basic-group admin fixture identities are not distinct "
			  "session-owned objects with the same user id");
	if (!adminSessionIdentitiesMatch && !adminIdentityFailureInjected) {
		std::fprintf(stderr,
					 "basic-group admin fixture identities are not distinct "
					 "session-owned objects with the same user id\n");
	}
	const auto actionChatId = ChatId(1052);
	nativeLifecycleResults->StartCase("pinned-migration-fixture");
	const auto pinnedActionChatData
		= pinned->session().data().chat(actionChatId);
	ChatData *const pinnedActionChat = &*pinnedActionChatData;
	const auto pinnedActionPeer
		= not_null<PeerData *>(static_cast<PeerData *>(pinnedActionChat));
	pinned->session().api().processFullPeer(
		pinnedActionPeer,
		RegressionChatFullReply(actionChatId, 1, QString(), selfId));
	pinnedActionChat->setFlags(ChatDataFlag::Creator);
	const auto pinnedMigrationFixturePassed
		= pinnedActionChat->usesCustomServer()
		  && !pinnedActionChat->isDeactivated()
		  && !pinnedActionChat->migrateTo()
		  && !shouldInjectFailure("pinned-migration-fixture");
	recordChatCase(
		"pinned-migration-fixture", pinnedMigrationFixturePassed,
		"pinned migration fixture is not an active custom-server group");
	nativeLifecycleResults->StartCase("stock-basic-group-creator");
	const auto stockActionChat = stock->session().data().chat(actionChatId);
	const auto stockActionPeer
		= not_null<PeerData *>(static_cast<PeerData *>(&*stockActionChat));
	stock->session().api().processFullPeer(
		stockActionPeer, RegressionStockChatFullReply(
							 actionChatId, 1, u"+10000000001"_q, selfId));
	stockActionChat->setFlags(ChatDataFlag::Creator);
	const auto stockCreatorDefaultRightsAreUnchanged
		= !stockActionChat->usesCustomServer()
		  && stockActionChat->defaultAdminRights(stockSelf).flags
				 == ChatAdminRightsInfo(ChatAdminRight::Other
										| ChatAdminRight::ChangeInfo
										| ChatAdminRight::DeleteMessages
										| ChatAdminRight::BanUsers
										| ChatAdminRight::InviteByLinkOrAdd
										| ChatAdminRight::PinMessages
										| ChatAdminRight::ManageCall
										| ChatAdminRight::AddAdmins)
						.flags;
	const auto stockCreatorPassed
		= HasExpectedParticipants(stockActionChat, selfId)
		  && stockCreatorDefaultRightsAreUnchanged
		  && stockActionChat->canEditInformation()
		  && stockActionChat->canAddMembers() && stockActionChat->canAddAdmins()
		  && stockActionChat->canBanMembers();
	recordChatCase(
		"stock-basic-group-creator", stockCreatorPassed,
		"stock creator defaults or supported basic-group actions changed");
	if (pinnedMigrationFixturePassed) {
		nativeLifecycleResults->StartCase("pinned-basic-group-creator");
		const auto pinnedCreatorPassed
			= HasExpectedParticipants(pinnedActionChat, selfId)
			  && pinnedActionChat->canEditInformation()
			  && pinnedActionChat->canAddMembers()
			  && pinnedActionChat->canAddAdmins()
			  && pinnedActionChat->canBanMembers();
		recordChatCase(
			"pinned-basic-group-creator", pinnedCreatorPassed,
			"pinned creator lost a supported basic-group admin action");
	} else {
		nativeLifecycleResults->Skip("pinned-basic-group-creator",
									 "dependency-pinned-migration-fixture");
	}
	if (adminSessionIdentitiesMatch) {
		nativeLifecycleResults->StartCase("stock-full-list-admin");
		const auto memberActionChatId = ChatId(1053);
		const auto memberActionChat
			= stock->session().data().chat(memberActionChatId);
		const auto memberActionPeer
			= not_null<PeerData *>(static_cast<PeerData *>(&*memberActionChat));
		stock->session().api().processFullPeer(
			memberActionPeer,
			RegressionStockChatFullReply(memberActionChatId, 1,
										 u"+10000000001"_q, UserId(2)));

		const auto adminActionChatId = ChatId(1054);
		const auto adminActionChat
			= stock->session().data().chat(adminActionChatId);
		const auto adminActionPeer
			= not_null<PeerData *>(static_cast<PeerData *>(&*adminActionChat));
		stock->session().api().processFullPeer(
			adminActionPeer,
			RegressionStockChatFullReply(adminActionChatId, 1,
										 u"+10000000001"_q, UserId(2), true));
		const auto stockAdminDefaultRightsAreUnchanged
			= !adminActionChat->usesCustomServer()
			  && adminActionChat->defaultAdminRights(stockSelf).flags
					 == ChatAdminRightsInfo(ChatAdminRight::Other
											| ChatAdminRight::ChangeInfo
											| ChatAdminRight::DeleteMessages
											| ChatAdminRight::BanUsers
											| ChatAdminRight::InviteByLinkOrAdd
											| ChatAdminRight::PinMessages
											| ChatAdminRight::ManageCall)
							.flags;
		const auto fullListAdminRightsMatch = BasicGroupAdminRightsMatch(
			adminActionChat, "stock full-list promotion", true);
		const auto stockFullListAdminPassed
			= stockAdminDefaultRightsAreUnchanged
			  && HasExpectedParticipants(adminActionChat, UserId(2))
			  && adminActionChat->admins.contains(stockSelf)
			  && fullListAdminRightsMatch;
		recordChatCase(
			"stock-full-list-admin", stockFullListAdminPassed,
			"official basic-group admin defaults, moderation rights, or "
			"creator-only powers were incorrect");

		nativeLifecycleResults->StartCase("stock-full-list-demotion");
		const auto fullListDemotionChatId = ChatId(1057);
		const auto fullListDemotionChat
			= stock->session().data().chat(fullListDemotionChatId);
		const auto fullListDemotionPeer = not_null<PeerData *>(
			static_cast<PeerData *>(&*fullListDemotionChat));
		stock->session().api().processFullPeer(
			fullListDemotionPeer,
			RegressionStockChatFullReply(fullListDemotionChatId, 1,
										 u"+10000000001"_q, UserId(2), true));
		const auto fullListDemotionSeedRightsMatch = BasicGroupAdminRightsMatch(
			fullListDemotionChat, "stock full-list demotion seed", true);
		const auto fullListDemotionSeedPassed
			= fullListDemotionChat->admins.contains(stockSelf)
			  && fullListDemotionSeedRightsMatch;
		Data::ApplyChatUpdate(
			fullListDemotionChat,
			MTP_chatParticipants(
				MTP_long(fullListDemotionChatId.bare),
				MTP_vector<MTPChatParticipant>({
					MTP_chatParticipantCreator(
						MTP_flags(MTPDchatParticipantCreator::Flags()),
						MTP_long(UserId(2).bare), MTP_string(QString())),
					MTP_chatParticipant(MTP_flags(MTPDchatParticipant::Flags()),
										MTP_long(selfId.bare),
										MTP_long(UserId(2).bare), MTP_int(0),
										MTP_string(QString())),
					MTP_chatParticipant(MTP_flags(MTPDchatParticipant::Flags()),
										MTP_long(UserId(9).bare),
										MTP_long(selfId.bare), MTP_int(0),
										MTP_string(QString())),
				}),
				MTP_int(2)));
		const auto fullListDemotionRightsMatch = BasicGroupAdminRightsMatch(
			fullListDemotionChat, "stock full-list demotion", false);
		const auto fullListDemotionPassed
			= fullListDemotionSeedPassed
			  && HasExpectedParticipants(fullListDemotionChat, UserId(2))
			  && !fullListDemotionChat->admins.contains(stockSelf)
			  && fullListDemotionChat->adminRights() == ChatAdminRights()
			  && fullListDemotionRightsMatch;
		recordChatCase(
			"stock-full-list-demotion", fullListDemotionPassed,
			"normal-server full-list demotion retained admin rights or "
			"moderation controls");

		nativeLifecycleResults->StartCase("custom-full-list-admin");
		const auto customAdminActionChat
			= pinned->session().data().chat(adminActionChatId);
		const auto customAdminActionPeer = not_null<PeerData *>(
			static_cast<PeerData *>(&*customAdminActionChat));
		const auto customDisplayRights
			= customAdminActionChat->defaultAdminRights(customSelf).flags;
		const auto customDefaultRightsAreRoleOnly
			= customAdminActionChat->usesCustomServer()
			  && customDisplayRights
					 == ChatAdminRightsInfo(ChatAdminRight::Other).flags;
		customAdminActionChat->setAdminRights(
			OverbroadBasicGroupAdminRightsForRegression());
		const auto customFullListSeedRightsMatch = BasicGroupAdminRightsMatch(
			customAdminActionChat, "custom full-list promotion seed", true);
		const auto customFullListSeedPassed
			= customAdminActionChat->adminRights() != ChatAdminRights()
			  && customFullListSeedRightsMatch;
		pinned->session().api().processFullPeer(
			customAdminActionPeer,
			RegressionChatFullReply(adminActionChatId, 1, u"+10000000001"_q,
									UserId(2), true));
		const auto customAdminRightsMatch = BasicGroupAdminRightsMatch(
			customAdminActionChat, "custom full-list promotion", false);
		const auto customFullListAdminPassed
			= customDefaultRightsAreRoleOnly && customFullListSeedPassed
			  && HasExpectedParticipants(customAdminActionChat, UserId(2))
			  && customAdminActionChat->admins.contains(customSelf)
			  && !customAdminActionChat->admins.contains(stockSelf)
			  && customAdminActionChat->adminRights() == ChatAdminRights()
			  && customAdminRightsMatch;
		recordChatCase(
			"custom-full-list-admin", customFullListAdminPassed,
			"custom-server basic-group admin defaults or assigned rights "
			"included privileged powers");

		nativeLifecycleResults->StartCase("stock-live-admin-promotion");
		const auto liveAdminChatId = ChatId(1055);
		const auto liveAdminChat
			= stock->session().data().chat(liveAdminChatId);
		const auto liveAdminPeer
			= not_null<PeerData *>(static_cast<PeerData *>(&*liveAdminChat));
		stock->session().api().processFullPeer(
			liveAdminPeer,
			RegressionStockChatFullReply(liveAdminChatId, 1, u"+10000000001"_q,
										 UserId(2)));
		Data::ApplyChatUpdate(
			liveAdminChat,
			MTP_updateChatParticipantAdmin(MTP_long(liveAdminChatId.bare),
										   MTP_long(selfId.bare),
										   MTP_boolTrue(), MTP_int(2))
				.c_updateChatParticipantAdmin());
		const auto livePromotionRightsMatch = BasicGroupAdminRightsMatch(
			liveAdminChat, "stock incremental promotion", true);
		const auto stockLivePromotionPassed
			= liveAdminChat->admins.contains(stockSelf)
			  && livePromotionRightsMatch
			  && !shouldInjectFailure("stock-live-admin-promotion");
		recordChatCase(
			"stock-live-admin-promotion", stockLivePromotionPassed,
			"incremental official basic-group promotion lost admin rights "
			"or granted creator-only powers");
		if (stockLivePromotionPassed) {
			nativeLifecycleResults->StartCase("stock-live-admin-demotion");
			Data::ApplyChatUpdate(
				liveAdminChat,
				MTP_updateChatParticipantAdmin(MTP_long(liveAdminChatId.bare),
											   MTP_long(selfId.bare),
											   MTP_boolFalse(), MTP_int(3))
					.c_updateChatParticipantAdmin());
			const auto liveDemotionRightsMatch = BasicGroupAdminRightsMatch(
				liveAdminChat, "stock incremental demotion", false);
			const auto stockLiveDemotionPassed
				= !liveAdminChat->admins.contains(stockSelf)
				  && liveDemotionRightsMatch;
			recordChatCase(
				"stock-live-admin-demotion", stockLiveDemotionPassed,
				"incremental basic-group demotion did not clear admin display "
				"state");
		} else {
			nativeLifecycleResults->Skip(
				"stock-live-admin-demotion",
				"dependency-stock-live-admin-promotion");
		}

		nativeLifecycleResults->StartCase("custom-live-admin-promotion");
		const auto customLiveAdminChatId = ChatId(1056);
		const auto customLiveAdminChat
			= pinned->session().data().chat(customLiveAdminChatId);
		const auto customLiveAdminPeer = not_null<PeerData *>(
			static_cast<PeerData *>(&*customLiveAdminChat));
		pinned->session().api().processFullPeer(
			customLiveAdminPeer,
			RegressionChatFullReply(customLiveAdminChatId, 1, u"+10000000001"_q,
									UserId(2)));
		customLiveAdminChat->setAdminRights(
			OverbroadBasicGroupAdminRightsForRegression());
		const auto customLiveSeedRightsMatch = BasicGroupAdminRightsMatch(
			customLiveAdminChat, "custom incremental promotion seed", true);
		const auto customLiveSeedPassed
			= customLiveAdminChat->adminRights() != ChatAdminRights()
			  && customLiveSeedRightsMatch;
		Data::ApplyChatUpdate(
			customLiveAdminChat,
			MTP_updateChatParticipantAdmin(MTP_long(customLiveAdminChatId.bare),
										   MTP_long(selfId.bare),
										   MTP_boolTrue(), MTP_int(2))
				.c_updateChatParticipantAdmin());
		const auto customPromotionRightsMatch = BasicGroupAdminRightsMatch(
			customLiveAdminChat, "custom incremental promotion", false);
		const auto customLivePromotionPassed
			= customLiveSeedPassed
			  && customLiveAdminChat->admins.contains(customSelf)
			  && !customLiveAdminChat->admins.contains(stockSelf)
			  && customLiveAdminChat->adminRights() == ChatAdminRights()
			  && customPromotionRightsMatch
			  && !shouldInjectFailure("custom-live-admin-promotion");
		recordChatCase(
			"custom-live-admin-promotion", customLivePromotionPassed,
			"incremental custom-server promotion gained admin rights or "
			"creator-only powers");
		if (customLivePromotionPassed) {
			nativeLifecycleResults->StartCase("custom-live-admin-demotion");
			Data::ApplyChatUpdate(customLiveAdminChat,
								  MTP_updateChatParticipantAdmin(
									  MTP_long(customLiveAdminChatId.bare),
									  MTP_long(selfId.bare), MTP_boolFalse(),
									  MTP_int(3))
									  .c_updateChatParticipantAdmin());
			const auto customDemotionRightsMatch = BasicGroupAdminRightsMatch(
				customLiveAdminChat, "custom incremental demotion", false);
			const auto customLiveDemotionPassed
				= !customLiveAdminChat->admins.contains(customSelf)
				  && !customLiveAdminChat->admins.contains(stockSelf)
				  && customLiveAdminChat->adminRights() == ChatAdminRights()
				  && customDemotionRightsMatch;
			recordChatCase("custom-live-admin-demotion",
						   customLiveDemotionPassed,
						   "incremental custom-server demotion did not clear "
						   "admin display "
						   "state");
		} else {
			nativeLifecycleResults->Skip(
				"custom-live-admin-demotion",
				"dependency-custom-live-admin-promotion");
		}
	} else {
		for (const auto name : {
				 "stock-full-list-admin",
				 "stock-full-list-demotion",
				 "custom-full-list-admin",
				 "stock-live-admin-promotion",
				 "stock-live-admin-demotion",
				 "custom-live-admin-promotion",
				 "custom-live-admin-demotion",
			 }) {
			nativeLifecycleResults->Skip(name,
										 "dependency-admin-session-identities");
		}
	}
	nativeLifecycleResults->StartCase("post-close-window-lifecycle");
	const auto postCloseWindowPassed = windowsMatch("after primary close");
	recordChatCase("post-close-window-lifecycle", postCloseWindowPassed,
				   "primary close changed the separate session windows");

	struct MigrationResult {
		int done = 0;
		int failed = 0;
		QString error;
	};
	const auto migration = std::make_shared<MigrationResult>();
	ReportCallRegressionCheckpoint("migration callback begin");
	if (pinnedMigrationFixturePassed) {
		nativeLifecycleResults->StartCase("chat-migration");
		pinned->session().api().migrateChat(
			not_null<ChatData *>(pinnedActionChat),
			[migration](not_null<ChannelData *>) { ++migration->done; },
			[migration](const QString &error) {
				++migration->failed;
				migration->error = error;
			});
	} else {
		nativeLifecycleResults->Skip("chat-migration",
									 "dependency-pinned-migration-fixture");
	}
	nativeLifecycleResults->asyncPending = true;
	crl::on_main([=] {
		if (pinnedMigrationFixturePassed) {
			std::fprintf(
				stderr,
				"Pinned migration regression: done=%d failed=%d error=%s\n",
				migration->done, migration->failed,
				migration->error.toUtf8().constData());
			const auto migrationPassed
				= migration->done == 0 && migration->failed == 1
				  && migration->error == u"CLIENT_BAD_MIGRATION"_q;
			recordChatCase(
				"chat-migration", migrationPassed,
				"pinned basic-group migration was not rejected locally");
		}
		RunProtectedCacheCleanupRegression(
			stock, pinned, stockCachePath, stockMediaCachePath, pinnedCachePath,
			pinnedMediaCachePath, nativeLifecycleResults);
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		if (!nativeLifecycleResults->Passed()) {
			done(FailChatParticipantsRegression(
				"one or more named native lifecycle cases failed"));
			return;
		}
		std::fprintf(stderr, "Chat participants regression passed.\n");
		done(0);
	});
	ReportCallRegressionCheckpoint("migration callback scheduled");
	return 0;
}

[[nodiscard]] bool ReadOnlyUsernameInputRejectsWordDeletion() {
	const auto shortcuts
		= QKeySequence::keyBindings(QKeySequence::DeleteStartOfWord);
	if (shortcuts.isEmpty()) {
		return false;
	}
	Ui::UsernameInput input(nullptr, st::defaultInputField,
							rpl::single(u"@username"_q), u"operator"_q,
							QString());
	Ui::UsernameInput editable(nullptr, st::defaultInputField,
							   rpl::single(u"@username"_q), u"operator"_q,
							   QString());
	input.setReadOnly(true);
	Ui::EditPeer::UsernameEditorFlow flow;
	flow.inputChanged(u"operator"_q, true);
	const auto policy = Data::details::UsernamePolicy{
		.minLength = 2,
		.maxLength = 32,
		.pattern = u"^[A-Za-z][A-Za-z0-9_]{1,31}$"_q,
	};
	auto requests = 0;
	auto checkStarted = false;
	QObject::connect(&input, &Ui::MaskedInputField::changed, &input, [&] {
		const auto name = input.getLastText();
		flow.inputChanged(name, Data::details::IsValidUsername(name, policy));
		checkStarted = flow.checkAccount(
			name, [&](const QString &, auto, auto) { ++requests; }, [](bool) {},
			[](const QString &, auto, bool) {});
	});
	for (const auto &shortcut : shortcuts) {
		const auto key = shortcut[0];
		input.setSelection(6, 2);
		auto event
			= QKeyEvent(QEvent::KeyPress, key.key(), key.keyboardModifiers());
		QCoreApplication::sendEvent(&input, &event);
		if (input.text() != u"operator"_q
			|| input.getLastText() != u"operator"_q
			|| input.selectedText() != u"or"_q || requests != 0
			|| checkStarted) {
			std::fprintf(
				stderr,
				"Read-only username shortcut changed the handle or sent "
				"an availability request: handle=%s requests=%d.\n",
				input.text().toUtf8().constData(), requests);
			return false;
		}
		editable.setText(u"operator"_q);
		editable.setSelection(6, 2);
		auto editableEvent
			= QKeyEvent(QEvent::KeyPress, key.key(), key.keyboardModifiers());
		QCoreApplication::sendEvent(&editable, &editableEvent);
		if (editable.text() != u"operat"_q) {
			return false;
		}
	}
	std::fprintf(stderr, "Read-only username shortcut regression passed: "
						 "handle=operator requests=0.\n");
	return true;
}

[[nodiscard]] int StartAccountLifecycleRegression(Fn<void(int)> done) {
	auto nativeLifecycleResults = std::make_shared<NativeLifecycleResults>();
	const auto injectedFailCases
		= qEnvironmentVariable("TDESKTOP_AUTH_LIFECYCLE_REGRESSION_FAIL_CASE")
			  .split(',', Qt::SkipEmptyParts);
	const auto shouldInjectFailure = [&](const char *name) {
		return injectedFailCases.contains(QString::fromLatin1(name));
	};
	nativeLifecycleResults->StartCase("username-input");
	const auto usernameInputPassed = ReadOnlyUsernameInputRejectsWordDeletion()
									 && !shouldInjectFailure("username-input");
	nativeLifecycleResults->Report("username-input", usernameInputPassed);
	nativeLifecycleResults->StartCase("teagram-icon-persistence");
	const auto teagramIconPersistencePassed
		= TeagramIconChoicePersistsAcrossSettingsReload()
		  && !shouldInjectFailure("teagram-icon-persistence");
	nativeLifecycleResults->Report("teagram-icon-persistence",
								   teagramIconPersistencePassed);
	nativeLifecycleResults->StartCase("account-lifecycle-prerequisites");
	const auto failAccountPrerequisite = [&](const char *reason) {
		std::fprintf(stderr, "Account lifecycle fixture failed: %s\n", reason);
		nativeLifecycleResults->Report("account-lifecycle-prerequisites",
									   false);
		nativeLifecycleResults->SkipUnreported(
			"dependency-account-lifecycle-prerequisites");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		return 1;
	};
	const auto failureVariable
		= QByteArray("TDESKTOP_FAIL_MTP_AUTHORIZATION_WRITE");
	const auto failWrites
		= gsl::finally([&] { qunsetenv(failureVariable.constData()); });
	ReportCallRegressionCheckpoint("account lifecycle setup begins");

	auto &domain = Core::App().domain();
	if (!domain.started()) {
		return failAccountPrerequisite("application domain did not start");
	}
	if (!Core::App().activePrimaryWindow()) {
		return failAccountPrerequisite(
			"application did not create the primary window fixture");
	}
	if (domain.accounts().size() != 1
		|| domain.accounts().front().account->sessionExists()) {
		return failAccountPrerequisite(
			"regression requires one fresh account in its isolated workdir");
	}
	auto fixtures = ProtectedCacheFixtures();
	if (!SetProtectedCacheFixturePaths(&fixtures)) {
		return failAccountPrerequisite(
			"could not prepare protected cache fixtures");
	}
	nativeLifecycleResults->Report("account-lifecycle-prerequisites", true);
	nativeLifecycleResults->StartCase("legacy-cleanup-symlink");
	const auto legacyCleanupPassed
		= RunLegacyCleanupSymlinkRegression(fixtures)
		  && !shouldInjectFailure("legacy-cleanup-symlink");
	nativeLifecycleResults->Report("legacy-cleanup-symlink",
								   legacyCleanupPassed);
	if (!legacyCleanupPassed) {
		std::fprintf(
			stderr,
			"Protected storage regression failed: legacy cleanup followed "
			"a protected account-directory symlink.\n");
	}

	// This is the production post-auth caller. It must keep the session
	// unpublished until the asynchronous authorization write completes.
	auto account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	const auto cacheKey = Storage::Cache::Key{
		0x4d41494e31303632ULL,
		0x4341434845504159ULL,
	};
	const auto cachePayload = QByteArray("main-1062-cache-regression-payload");
	nativeLifecycleResults->StartCase("cache-callback-timeout");
	const auto cacheCallbackTimeoutPassed
		= CacheCallbackTimeoutIsSafe()
		  && !shouldInjectFailure("cache-callback-timeout");
	nativeLifecycleResults->Report("cache-callback-timeout",
								   cacheCallbackTimeoutPassed);
	nativeLifecycleResults->StartCase("account-authorization-lifecycle");
	const auto failAccountLifecycle = [&](const char *reason) {
		std::fprintf(stderr, "Account lifecycle regression failed: %s\n",
					 reason);
		nativeLifecycleResults->Report("account-authorization-lifecycle",
									   false);
		nativeLifecycleResults->SkipUnreported(
			"dependency-account-authorization-lifecycle");
		nativeLifecycleResults->finalized = true;
		nativeLifecycleResults->ReportSummary();
		return 1;
	};
	if (!IncompleteStoredSessionStartsPaused(domain)) {
		return failAccountLifecycle(
			"Account::start restored an incomplete stored session or did not "
			"keep its enrollment request paused");
	}
	if (!WriteCachePayload(account, cacheKey, cachePayload)) {
		return failAccountLifecycle("could not seed the cache payload");
	}
	if (!account->sessionExists()
		&& !account->mtp().dcOptions().hasCustomServer()
		&& (!account->mtp().dcOptions().unenrolled()
			|| !account->mtp().dcOptions().configEnumDcIds().empty())) {
		// A fresh account is allowed to show enrollment, but it must not
		// carry the built-in production table while it waits there.
		return failAccountLifecycle(
			"fresh account retained production endpoints before enrollment");
	}
	// Sender destruction must cancel a refused request before queued delivery.
	account->mtp().stopForServerEnrollment();
	auto cancelledFailures = 0;
	{
		auto sender = MTP::Sender(&account->mtp());
		const auto requestId
			= sender.request(MTPupdates_GetState())
				  .fail([&](const MTP::Error &) { ++cancelledFailures; })
				  .send();
		if (!sender.pending(requestId)) {
			return failAccountLifecycle(
				"stopped sender did not retain its request");
		}
	}
	QCoreApplication::processEvents();
	if (cancelledFailures) {
		return failAccountLifecycle(
			"destroyed sender delivered a cancelled request");
	}
	auto liveFailures = 0;
	{
		auto sender = MTP::Sender(&account->mtp());
		const auto requestId
			= sender.request(MTPupdates_GetState())
				  .fail([&](const MTP::Error &error) {
					  if (MTP::IsServerEnrollmentPausedError(error)) {
						  ++liveFailures;
					  }
				  })
				  .send();
		if (!sender.pending(requestId)) {
			return failAccountLifecycle(
				"paused sender did not retain its request");
		}
		QCoreApplication::processEvents();
		if (sender.pending(requestId) || liveFailures != 1) {
			return failAccountLifecycle(
				"paused request was not rejected locally");
		}
	}
	const auto originalKey = RegressionServerKey();
	const auto originalFingerprint = originalKey->fingerprint();
	if (!ConfigurePinnedServer(account, originalKey)) {
		return failAccountLifecycle("could not pin the test server");
	}
	Storage::details::Sync();
	Storage::details::PauseWriteSchedulingForTest();
	auto writesPaused = true;
	const auto resumeWrites = gsl::finally([&] {
		if (writesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	// This key-write request is queued before createSessionAsync, then runs
	// while the first-login cache binding is still pending.
	account->mtp().dcPersistentKeyChanged(2, RegressionAuthKey(0x5C));
	account->setSessionUserId(UserId(4242));
	auto earlyWriteCompletion = false;
	account->createSessionAsync(RegressionUser(UserId(4242), true, QString()),
								std::make_unique<Main::SessionSettings>(),
								[&](bool) { earlyWriteCompletion = true; });
	if (earlyWriteCompletion || account->sessionExists()
		|| Tests::AccountLifecycleRegressionAccess::hasUnpublishedSession(
			*account)) {
		return failAccountLifecycle("async session construction ran before "
									"authorization persistence");
	}
	QCoreApplication::processEvents();
	Storage::details::Sync();
	const auto pendingConfig
		= account->local().readMtpConfigForRegressionTest();
	if (account->local().mtpAuthorizationDataExistsForRegressionTest()
		|| (pendingConfig && pendingConfig->dcOptions().isAuthorized(2))
		|| account->local().mtpAuthorizationWriteFailed()) {
		return failAccountLifecycle("ordinary MTP writes persisted a pending "
									"authorization before its intent");
	}
	account->cancelPendingSessionCreation();
	Storage::details::ResumeWriteSchedulingForTest();
	writesPaused = false;
	Storage::details::Sync();
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	// This fixture set a synthetic restored user above. Clear it before the
	// key-reset case so reset cannot synchronously restore a session.
	account->setSessionUserId(UserId());
	Tests::AccountLifecycleRegressionAccess::resetAuthorizationKeys(*account);
	if (!ConfigurePinnedServer(account, originalKey)) {
		return failAccountLifecycle("could not restore the test server after "
									"the pending-write fixture");
	}
	auto cancelledCompletion = false;
	auto cancelledResult = true;
	account->createSessionAsync(RegressionUser(UserId(4242), true, QString()),
								std::make_unique<Main::SessionSettings>(),
								[&](bool created) {
									cancelledResult = created;
									cancelledCompletion = true;
								});
	Tests::AccountLifecycleRegressionAccess::resetAuthorizationKeys(*account);
	if (!cancelledCompletion || cancelledResult || account->sessionExists()) {
		return failAccountLifecycle(
			"authorization-key reset did not cancel pending session creation");
	}
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	if (account->sessionExists()) {
		return failAccountLifecycle(
			"canceled authorization completion published a late session");
	}
	if (!ConfigurePinnedServer(account, originalKey)) {
		return failAccountLifecycle(
			"could not restore the test server after key-reset cancellation");
	}
	const auto pendingRemoval = domain.add(MTP::Environment::Production);
	pendingRemoval->mtp().stopForServerEnrollment();
	if (!ConfigurePinnedServer(pendingRemoval, originalKey)) {
		return failAccountLifecycle(
			"could not pin the account-removal cache-binding fixture");
	}
	const auto pendingRemovalBindingFiles
		= pendingRemoval->local().serverCacheBindingFilesForRegressionTest();
	const auto pendingRemovalLifetime = base::make_weak(pendingRemoval.get());
	ResetLifecycleWriteCountsForRegressionTest();
	Storage::details::PauseWriteSchedulingForTest();
	auto removalWritesPaused = true;
	const auto resumeRemovalWrites = gsl::finally([&] {
		if (removalWritesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	auto removalCompleted = false;
	auto removalResult = true;
	pendingRemoval->createSessionAsync(
		RegressionUser(UserId(4243), true, QString()),
		std::make_unique<Main::SessionSettings>(), [&](bool created) {
			removalResult = created;
			removalCompleted = true;
		});
	if (removalCompleted) {
		return failAccountLifecycle(
			"account-removal fixture did not leave session creation pending");
	}
	// Drain the provisional binding write, then remove the account before its
	// main-thread completion can run. This races cancellation after the
	// writer's final cancellation check and requires rollback on that writer.
	Storage::details::Sync();
	if (pendingRemoval->local().checkServerCacheBinding(originalFingerprint,
														4243)
		!= Storage::ServerCacheBindingStatus::Match) {
		return failAccountLifecycle(
			"account-removal fixture did not commit its provisional binding");
	}
	const auto snapshotsBeforeRemoval
		= GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot;
	domain.removeRedundantAccounts();
	const auto snapshotsAfterRemoval
		= GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot;
	if (!removalCompleted || removalResult || !pendingRemovalLifetime.empty()
		|| snapshotsAfterRemoval != snapshotsBeforeRemoval) {
		return failAccountLifecycle("account removal did not cancel pending "
									"creation without a snapshot "
									"write");
	}
	Storage::details::ResumeWriteSchedulingForTest();
	removalWritesPaused = false;
	Storage::details::Sync();
	if (ranges::any_of(pendingRemovalBindingFiles, [](const QString &path) {
			return QFileInfo::exists(path);
		})) {
		return failAccountLifecycle(
			"account removal left the provisional server binding on disk");
	}
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after removing a pending cache binding");
	}
	account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (account->sessionExists() || !HasNoAuthorizationState(account)) {
		return failAccountLifecycle(
			"account removal restored pending authorization on restart");
	}

	// Forced logout must cancel the queued production session creation before
	// it can publish or leave authorization state that restores on restart.
	// RestartDomain creates a fresh MTP instance, so stop its live connection
	// attempts until this fixture explicitly triggers the auth-failure handler.
	account->mtp().stopForServerEnrollment();
	if (!account->local().ensureServerCacheBinding(Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = originalFingerprint,
			.userIdKnown = true,
			.userId = 4242,
		})) {
		return failAccountLifecycle(
			"could not seed the pending-session cache binding");
	}
	account->setSessionUserId(UserId(4242));
	ResetLifecycleWriteCountsForRegressionTest();
	Storage::details::PauseWriteSchedulingForTest();
	auto logoutWritesPaused = true;
	const auto resumeLogoutWrites = gsl::finally([&] {
		if (logoutWritesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	auto logoutCompletion = false;
	auto logoutResult = true;
	account->createSessionAsync(RegressionUser(UserId(4242), true, QString()),
								std::make_unique<Main::SessionSettings>(),
								[&](bool created) {
									logoutResult = created;
									logoutCompletion = true;
								});
	if (logoutCompletion || account->sessionExists()
		|| !account->local().mtpAuthorizationWriteFailed()
		|| GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot
			   != 0) {
		return failAccountLifecycle("forced-logout fixture did not leave an "
									"authorization write pending");
	}
	Storage::details::Sync();
	if (!WaitForRegressionCondition([&] {
			return GetLifecycleWriteCountsForRegressionTest()
					   .authorizationSnapshot
				   >= 1;
		})) {
		return failAccountLifecycle(
			"forced-logout fixture did not queue the authorization snapshot");
	}
	const auto forcedLogoutSnapshots
		= GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot;
	if (forcedLogoutSnapshots != 1) {
		std::fprintf(
			stderr,
			"Forced-logout fixture queued %d authorization snapshots.\n",
			forcedLogoutSnapshots);
		return failAccountLifecycle("forced-logout fixture queued an "
									"unexpected number of authorization "
									"snapshots");
	}
	Storage::details::Sync();
	Tests::AccountLifecycleRegressionAccess::triggerMtpGlobalFail(*account);
	Storage::details::ResumeWriteSchedulingForTest();
	logoutWritesPaused = false;
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	if (!logoutCompletion || logoutResult || account->sessionExists()
		|| !HasNoAuthorizationState(account)) {
		return failAccountLifecycle(
			"the main-DC auth failure handler retained the pending session");
	}
	Storage::details::Sync();
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	const auto snapshotsAfterFailure
		= GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot;
	if (account->sessionExists() || snapshotsAfterFailure != 1) {
		return failAccountLifecycle(
			"forced logout allowed a late session or authorization snapshot");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after pending forced logout");
	}
	account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (account->sessionExists() || !HasNoAuthorizationState(account)
		|| account->mtp().dcOptions().isAuthorized(2)) {
		return failAccountLifecycle(
			"forced logout restored pending authorization on restart");
	}
	if (!Main::details::CommitServerForget(
			&account->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4242,
			},
			[] {})
		|| !RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not clear the forced-logout authorization fixture");
	}
	account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	// Account teardown may rewrite an empty snapshot after Forget; ensure it
	// cannot restore the user from the failed pending authorization.
	const auto storedAuthorizationUser
		= account->local().storedMtpAuthorizationUserIdForRegressionTest();
	if (!account->mtp().dcOptions().unenrolled()
		|| !HasNoAuthorizationState(account)
		|| (storedAuthorizationUser && *storedAuthorizationUser == uint64(4242))
		|| account->local().checkServerCacheBinding(originalFingerprint, 4242)
			   != Storage::ServerCacheBindingStatus::Match) {
		return failAccountLifecycle(
			"forced-logout fixture did not return to a clean enrolled state");
	}

	// Commit a server pin through the production intro binding path while
	// authorization persistence is pending.
	const auto replacementAccount = domain.add(MTP::Environment::Production);
	replacementAccount->mtp().stopForServerEnrollment();
	const auto replacementKey = RegressionOtherServerKey();
	const auto replacementSelection
		= MTP::CheckServerSelection(u"127.0.0.1:8443"_q);
	if (!replacementSelection
		|| replacementSelection.policy
			   != MTP::ServerDiscoveryPolicy::LocalDirect) {
		return failAccountLifecycle(
			"could not prepare a local server selection for pin replacement");
	}
	auto replacementDiscovery = MTP::ServerDiscoveryResult();
	replacementDiscovery.status = MTP::ServerDiscoveryResponseStatus::Valid;
	replacementDiscovery.endpoint = replacementSelection.normalizedSelection;
	replacementDiscovery.dcId = 2;
	replacementDiscovery.key = *replacementKey;
	replacementDiscovery.policy = replacementSelection.policy;
	replacementDiscovery.origin
		= u"local:"_q + replacementSelection.normalizedSelection;
	const auto primary = Core::App().activePrimaryWindow();
	if (!primary) {
		return failAccountLifecycle("could not create the intro binding "
									"fixture without a primary window");
	}
	auto introData = Intro::details::Data{
		.controller = not_null<Window::Controller *>(primary),
	};
	auto usernameStepRequested = false;
	auto replacementCompletion = false;
	auto replacementResult = true;
	{
		auto bindingStep = Intro::details::ServerWidget(
			nullptr, replacementAccount,
			not_null<Intro::details::Data *>(&introData));
		bindingStep.setGoCallback([&](Intro::details::Step *next,
									  Intro::details::StackAction action,
									  Intro::details::Animate) {
			usernameStepRequested
				= (next != nullptr)
				  && (action == Intro::details::StackAction::Forward);
			delete next;
		});
		replacementAccount->setSessionUserId(UserId(4242));
		ResetLifecycleWriteCountsForRegressionTest();
		replacementAccount->createSessionAsync(
			RegressionUser(UserId(4242), true, QString()),
			std::make_unique<Main::SessionSettings>(), [&](bool created) {
				replacementResult = created;
				replacementCompletion = true;
			});
		if (replacementCompletion || replacementAccount->sessionExists()
			|| !replacementAccount->local().mtpAuthorizationWriteFailed()
			|| GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot
				   != 0) {
			return failAccountLifecycle(
				"pin-replacement fixture did not leave an "
				"authorization write pending");
		}
		bindingStep.commitBindingForRegressionTest(replacementSelection,
												   replacementDiscovery);
	}
	if (!usernameStepRequested || !replacementCompletion || replacementResult
		|| replacementAccount->sessionExists()
		|| !replacementAccount->mtp().getKeysForWrite().empty()
		|| !replacementAccount->local().hasStoredCustomServer()
		|| !replacementAccount->mtp().dcOptions().customServer().key
		|| replacementAccount->mtp()
				   .dcOptions()
				   .customServer()
				   .key->fingerprint()
			   != replacementKey->fingerprint()) {
		return failAccountLifecycle(
			"server-pin replacement did not cancel pending creation");
	}
	QCoreApplication::processEvents();
	QCoreApplication::processEvents();
	if (replacementAccount->sessionExists()
		|| GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot
			   != 0) {
		return failAccountLifecycle(
			"server-pin replacement allowed late authorization publication");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after pending pin replacement");
	}
	auto restoredReplacement = static_cast<Main::Account *>(nullptr);
	auto cleanAccount = static_cast<Main::Account *>(nullptr);
	for (const auto &accountWithIndex : domain.accounts()) {
		const auto candidate = accountWithIndex.account.get();
		if (candidate->local().hasStoredCustomServer()) {
			const auto config
				= candidate->local().readMtpConfigForRegressionTest();
			if (config && config->dcOptions().customServer().key
				&& config->dcOptions().customServer().key->fingerprint()
					   == replacementKey->fingerprint()) {
				restoredReplacement = candidate;
			}
		} else if (candidate->local().checkServerCacheBinding(
					   originalFingerprint, 4242)
				   == Storage::ServerCacheBindingStatus::Match) {
			cleanAccount = candidate;
		}
	}
	if (!restoredReplacement || !cleanAccount
		|| restoredReplacement->sessionExists()
		|| !HasNoAuthorizationState(not_null(restoredReplacement))
		|| !restoredReplacement->local().mtpAuthorizationWriteFailed()
		|| !restoredReplacement->mtp().config().blocked()
		|| restoredReplacement->mtp().dcOptions().isAuthorized(2)) {
		return failAccountLifecycle(
			"pin replacement restored stale authorization on restart");
	}
	if (!Main::details::CommitServerForget(
			&restoredReplacement->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4242,
			},
			[] {})) {
		return failAccountLifecycle(
			"could not clear the blocked pin-replacement account state");
	}
	domain.activate(not_null<Main::Account *>(cleanAccount));
	domain.removeRedundantAccounts();
	QCoreApplication::processEvents();
	if (domain.accounts().size() != 1
		|| domain.accounts().front().account.get() != cleanAccount) {
		return failAccountLifecycle(
			"could not remove the blocked pin-replacement fixture account");
	}
	account = not_null<Main::Account *>(cleanAccount);
	if (!account->mtp().dcOptions().unenrolled()
		|| !HasNoAuthorizationState(account)
		|| account->local().mtpAuthorizationDataExistsForRegressionTest()
		|| !ConfigurePinnedServer(account, originalKey)) {
		return failAccountLifecycle(
			"pin-replacement fixture did not return to a clean enrolled state");
	}

	// Exercise successful publication at the account layer, then prove the
	// same authorization and self user restore from durable storage.
	account->setSessionUserId(UserId(4242));
	ResetLifecycleWriteCountsForRegressionTest();
	if (!account->local().writeMtpAuthorizationFailure()) {
		return failAccountLifecycle("could not seed the authorization failure "
									"marker for retry coverage");
	}
	const auto clearFailureVariable
		= QByteArray("TDESKTOP_FAIL_MTP_AUTHORIZATION_CLEAR_ONCE");
	qputenv(clearFailureVariable.constData(), "1");
	const auto resetClearFailureVariable
		= gsl::finally([&] { qunsetenv(clearFailureVariable.constData()); });
	Storage::details::PauseWriteSchedulingForTest();
	auto successfulWritesPaused = true;
	const auto resumeSuccessfulWrites = gsl::finally([&] {
		if (successfulWritesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	auto successfulCompletion = false;
	auto successfulResult = false;
	account->createSessionAsync(RegressionUser(UserId(4242), true, QString()),
								std::make_unique<Main::SessionSettings>(),
								[&](bool created) {
									successfulResult = created;
									successfulCompletion = true;
								});
	if (successfulCompletion || account->sessionExists()
		|| Tests::AccountLifecycleRegressionAccess::hasUnpublishedSession(
			*account)
		|| account->willHaveSessionUniqueId(nullptr) == 0
		|| GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot
			   != 0) {
		return failAccountLifecycle("successful async creation constructed or "
									"published before its authorization write");
	}
	auto duplicateCompletion = false;
	auto duplicateResult = true;
	account->createSessionAsync(RegressionUser(UserId(4242), true, QString()),
								std::make_unique<Main::SessionSettings>(),
								[&](bool created) {
									duplicateResult = created;
									duplicateCompletion = true;
								});
	if (!duplicateCompletion || duplicateResult || successfulCompletion
		|| account->sessionExists()) {
		return failAccountLifecycle("duplicate async creation was not refused "
									"while the first write was pending");
	}
	QCoreApplication::processEvents();
	Storage::details::ResumeWriteSchedulingForTest();
	successfulWritesPaused = false;
	if (!WaitForRegressionCondition([&] { return successfulCompletion; })
		|| !successfulResult || !account->sessionExists()
		|| !account->local().mtpAuthorizationDataExistsForRegressionTest()
		|| GetLifecycleWriteCountsForRegressionTest().authorizationSnapshot
			   != 1) {
		return failAccountLifecycle("successful async creation did not publish "
									"after authorization commit");
	}
	if (!WaitForRegressionCondition(
			[&] { return !account->local().mtpAuthorizationWriteFailed(); })) {
		return failAccountLifecycle(
			"failed authorization marker clear was not retried");
	}
	qunsetenv(clearFailureVariable.constData());
	const auto storedAuthorizationUserId
		= account->local().storedMtpAuthorizationUserIdForRegressionTest();
	if (!storedAuthorizationUserId || *storedAuthorizationUserId != 4242) {
		return failAccountLifecycle("durable authorization snapshot did not "
									"include its pending user id");
	}
	const auto systemUnlockWasEnabled
		= Core::App().settings().systemUnlockEnabled();
	const auto restorePasscodeState = gsl::finally([&] {
		if (domain.started() && domain.local().hasLocalPasscode()) {
			domain.local().setPasscode(QByteArray());
		}
		Core::App().settings().setSystemUnlockEnabled(systemUnlockWasEnabled);
	});
	// Startup must keep protection intact while the restored session is hidden.
	const auto restorePasscode = QByteArray("lifecycle-passcode");
	domain.local().setPasscode(restorePasscode);
	Core::App().settings().setSystemUnlockEnabled(true);
	auto restoreWritesPaused = false;
	const auto resumeRestoreWrites = gsl::finally([&] {
		if (restoreWritesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	if (!RestartDomain(domain, nullptr, true, &restoreWritesPaused,
					   restorePasscode)) {
		return failAccountLifecycle(
			"could not restart after successful async session creation");
	}
	account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (account->sessionExists()
		|| Tests::AccountLifecycleRegressionAccess::restoredSession(*account)
		|| account->mtp().isServerEnrollmentNetworkAllowed()
		|| !domain.local().hasLocalPasscode()
		|| !Core::App().settings().systemUnlockEnabled()) {
		return failAccountLifecycle(
			"startup published too early or cleared passcode protection "
			"while restoring the stored session");
	}
	Storage::details::ResumeWriteSchedulingForTest();
	restoreWritesPaused = false;
	if (!WaitForRegressionCondition([&] { return account->sessionExists(); })) {
		return failAccountLifecycle(
			"startup did not publish the restored session after its "
			"authorization write committed");
	}
	if (!WaitForRegressionCondition(
			[&] { return !account->local().mtpAuthorizationWriteFailed(); })) {
		return failAccountLifecycle(
			"startup did not clear the authorization failure marker after "
			"restoring the session");
	}
	if (!account->sessionExists()
		|| !account->local().mtpAuthorizationDataExistsForRegressionTest()
		|| account->local().mtpAuthorizationWriteFailed()
		|| !account->mtp().dcOptions().isAuthorized(2)
		|| account->local().checkServerCacheBinding(originalFingerprint, 4242)
			   != Storage::ServerCacheBindingStatus::Match
		|| !domain.local().hasLocalPasscode()
		|| !Core::App().settings().systemUnlockEnabled()) {
		return failAccountLifecycle(
			"successful async authorization did not restore after the "
			"passcode-protected restart");
	}
	domain.local().setPasscode(QByteArray());
	Core::App().settings().setSystemUnlockEnabled(systemUnlockWasEnabled);
	account->forcedLogOut();
	if (account->sessionExists() || !HasNoAuthorizationState(account)) {
		return failAccountLifecycle(
			"could not clear the successful async session fixture");
	}
	if (!Main::details::CommitServerForget(
			&account->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4242,
			},
			[] {})
		|| !RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not clear the successful async authorization fixture");
	}
	account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (!account->mtp().dcOptions().unenrolled()
		|| !HasNoAuthorizationState(account)
		|| account->local().mtpAuthorizationDataExistsForRegressionTest()
		|| !ConfigurePinnedServer(account, originalKey)) {
		return failAccountLifecycle("successful-session fixture did not return "
									"to a clean enrolled state");
	}
	// The saved active slot is empty and will be filtered on startup. Keep both
	// authorized secondary accounts while their stored sessions are restoring.
	const auto createStoredSession = [&](not_null<Main::Account *> stored,
										 UserId userId) {
		if (!ConfigurePinnedServer(stored, originalKey)) {
			return false;
		}
		stored->setSessionUserId(userId);
		struct Completion final {
			bool completed = false;
			bool committed = false;
		};
		const auto completion = std::make_shared<Completion>();
		stored->createSessionAsync(RegressionUser(userId, true, QString()),
								   std::make_unique<Main::SessionSettings>(),
								   [completion](bool result) {
									   completion->committed = result;
									   completion->completed = true;
								   });
		return WaitForRegressionCondition([&] { return completion->completed; })
			   && completion->committed && stored->sessionExists();
	};
	const auto secondary = domain.add(MTP::Environment::Production);
	const auto tertiary = domain.add(MTP::Environment::Production);
	if (domain.accounts().size() != 3
		|| !createStoredSession(secondary, UserId(5250))
		|| !createStoredSession(tertiary, UserId(6250))) {
		return failAccountLifecycle(
			"could not prepare stored secondary sessions for startup cleanup");
	}
	domain.activate(account);
	if (domain.accounts().front().index != 0
		|| domain.accounts().front().account.get() != account.get()) {
		return failAccountLifecycle(
			"could not keep the empty slot active for secondary restore");
	}
	auto multiRestoreWritesPaused = false;
	const auto resumeMultiRestoreWrites = gsl::finally([&] {
		if (multiRestoreWritesPaused) {
			Storage::details::ResumeWriteSchedulingForTest();
		}
	});
	if (!RestartDomain(domain, nullptr, true, &multiRestoreWritesPaused)) {
		return failAccountLifecycle(
			"could not restart with an unavailable active account slot");
	}
	QCoreApplication::processEvents();
	auto restoredSecondary = static_cast<Main::Account *>(nullptr);
	auto restoredTertiary = static_cast<Main::Account *>(nullptr);
	for (const auto &[index, restored] : domain.accounts()) {
		if (index == 1) {
			restoredSecondary = restored.get();
		} else if (index == 2) {
			restoredTertiary = restored.get();
		}
	}
	if (domain.accounts().size() != 2 || !restoredSecondary || !restoredTertiary
		|| restoredSecondary->sessionExists()
		|| restoredTertiary->sessionExists()
		|| restoredSecondary->willHaveSessionUniqueId(nullptr) != 5250
		|| restoredTertiary->willHaveSessionUniqueId(nullptr) != 6250) {
		return failAccountLifecycle(
			"startup cleanup removed a secondary account before its stored "
			"session restore completed");
	}
	Storage::details::ResumeWriteSchedulingForTest();
	multiRestoreWritesPaused = false;
	if (!WaitForRegressionCondition([&] {
			return restoredSecondary->sessionExists()
				   && restoredTertiary->sessionExists()
				   && Tests::AccountLifecycleRegressionAccess::
					   initialRefreshAdmitted(*restoredSecondary)
				   && Tests::AccountLifecycleRegressionAccess::
					   initialRefreshAdmitted(*restoredTertiary);
		})) {
		return failAccountLifecycle("secondary stored sessions or their first "
									"AppConfig refresh did not "
									"complete after restart");
	}
	if (restoredSecondary->session().userId() != UserId(5250)
		|| restoredTertiary->session().userId() != UserId(6250)) {
		return failAccountLifecycle(
			"secondary stored sessions restored the wrong users");
	}
	restoredSecondary->forcedLogOut();
	restoredTertiary->forcedLogOut();
	if (!Main::details::CommitServerForget(
			&restoredSecondary->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 5250,
			},
			[] {})
		|| !Main::details::CommitServerForget(
			&restoredTertiary->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 6250,
			},
			[] {})) {
		return failAccountLifecycle(
			"could not clear the restored secondary cache bindings");
	}
	domain.activate(not_null<Main::Account *>(restoredSecondary));
	domain.removeRedundantAccounts();
	QCoreApplication::processEvents();
	if (domain.accounts().size() != 1
		|| domain.accounts().front().account.get() != restoredSecondary) {
		return failAccountLifecycle(
			"could not clean up the secondary restore fixture");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after cleaning the secondary restore fixture");
	}
	account
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (!ConfigurePinnedServer(account, originalKey)) {
		return failAccountLifecycle("could not restore the pinned server "
									"before post-auth failure test");
	}
	if (!WriteCachePayload(account, cacheKey, cachePayload)
		|| !PersistedCachePayloadMatches(account, cacheKey, cachePayload)) {
		return failAccountLifecycle("could not seed the post-cleanup account "
									"cache payload for Forget tests");
	}

	account->setSessionUserId(UserId(4242));
	qputenv(failureVariable.constData(), "1");
	auto authorizationCompleted = false;
	auto published = true;
	account->createSessionAsync(RegressionUser(UserId(4242), true, QString()),
								std::make_unique<Main::SessionSettings>(),
								[&](bool created) {
									published = created;
									authorizationCompleted = true;
								});
	if (!WaitForRegressionCondition([&] { return authorizationCompleted; })) {
		qunsetenv(failureVariable.constData());
		return failAccountLifecycle(
			"asynchronous post-auth failure did not complete");
	}
	if (published || account->sessionExists()
		|| account->willHaveSessionUniqueId(nullptr) == 0
		|| !account->local().mtpAuthorizationWriteFailed()) {
		return failAccountLifecycle(
			"post-auth write failure published a session or lost its marker");
	}
	qunsetenv(failureVariable.constData());

	// The failed post-auth write already persisted the block marker; leaving
	// it in place verifies startup restores that durable block.
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after the post-auth write failure");
	}

	const auto blocked = FindAuthorizationBlockedAccount(domain);
	if (!blocked || !blocked->mtp().config().blocked()) {
		return failAccountLifecycle(
			"post-auth failure did not restore a blocked account");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after blocked account teardown");
	}
	const auto stillBlocked = FindAuthorizationBlockedAccount(domain);
	if (!stillBlocked || !stillBlocked->mtp().config().blocked()) {
		return failAccountLifecycle(
			"blocked teardown cleared the durable authorization failure");
	}
	const auto restarted = Main::details::CommitServerForget(
		&stillBlocked->local(),
		Storage::ServerCacheBinding{
			.fingerprintKnown = true,
			.fingerprint = originalFingerprint,
			.userIdKnown = true,
			.userId = 4242,
		},
		[] {});
	if (!restarted || stillBlocked->local().hasStoredCustomServer()
		|| stillBlocked->local().mtpAuthorizationWriteFailed()) {
		return failAccountLifecycle(
			"Forget did not durably clear the blocked server state");
	}
	if (stillBlocked->local().mtpAuthorizationDataExistsForRegressionTest()) {
		return failAccountLifecycle(
			"Forget left the persisted authorization snapshot before restart");
	}

	if (!RestartDomain(domain)) {
		return failAccountLifecycle("could not restart after Forget");
	}
	const auto forgotten
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (!PersistedCachePayloadMatches(forgotten, cacheKey, cachePayload)
		|| !forgotten->mtp().dcOptions().unenrolled()
		|| forgotten->mtp().dcOptions().blocked()
		|| forgotten->local().hasStoredCustomServer()
		|| forgotten->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(forgotten)
		|| !forgotten->mtp().dcOptions().configEnumDcIds().empty()) {
		return failAccountLifecycle(
			"Forget did not restart unenrolled without auth data or endpoints");
	}
	auto pausedFailures = 0;
	{
		auto sender = MTP::Sender(&forgotten->mtp());
		const auto requestId
			= sender.request(MTPupdates_GetState())
				  .fail([&](const MTP::Error &error) {
					  if (MTP::IsServerEnrollmentPausedError(error)) {
						  ++pausedFailures;
					  }
				  })
				  .send();
		if (!sender.pending(requestId)) {
			return failAccountLifecycle(
				"unenrolled sender did not retain its request");
		}
		QCoreApplication::processEvents();
		if (sender.pending(requestId) || pausedFailures != 1) {
			return failAccountLifecycle(
				"unenrolled request was not rejected locally");
		}
	}

	const auto initialKey = RegressionAuthKey(0x11);
	forgotten->mtp().dcPersistentKeyChanged(2, initialKey);
	auto endpointRefreshDiscovery = LocalEndpointRefreshDiscoveryStub();
	if (!endpointRefreshDiscovery.listening()
		|| !endpointRefreshDiscovery.splitDiscoveryRequestIsBuffered()
		|| !endpointRefreshDiscovery.originalEndpointUnreachable()
		|| !endpointRefreshDiscovery.configureOriginalPin(forgotten,
														  originalKey)) {
		return failAccountLifecycle("could not prepare the local endpoint "
									"refresh fixture after Forget");
	}
	forgotten->setSessionUserId(UserId(4242));
	const auto sessionCreated = forgotten->createSession(
		RegressionUser(UserId(4242), true, QString()),
		std::make_unique<Main::SessionSettings>());
	const auto cacheReady
		= sessionCreated && WaitForRegressionCondition([&] {
			  return forgotten->session().data().cacheIfAllowed() != nullptr;
		  });
	if (!sessionCreated || !cacheReady || !forgotten->sessionExists()
		|| forgotten->serverCacheBindingMismatchPending()
		|| forgotten->local().checkServerCacheBinding(originalFingerprint, 4242)
			   != Storage::ServerCacheBindingStatus::Match
		|| !CachePayloadMatches(forgotten->session().data().cache(), cacheKey,
								cachePayload)) {
		return failAccountLifecycle("matching server and user identity did not "
									"reuse the retained cache payload");
	}
	forgotten->mtp().resume();
	if (!MtpRequestCompletesAfterEndpointRefresh(forgotten, initialKey)) {
		return failAccountLifecycle(
			"accepted MTP request did not complete after endpoint refresh");
	}
	const auto finalKey = RegressionAuthKey(0x22);
	const auto finalKeyId = finalKey->keyId();
	forgotten->mtp().dcPersistentKeyChanged(2, finalKey);
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after active account teardown");
	}
	auto active
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (!active->sessionExists()) {
		return failAccountLifecycle(
			"active teardown regression fixture did not restore its self user");
	}
	if (!HasAuthKey(active, finalKeyId)
		|| !active->local().mtpAuthorizationDataExistsForRegressionTest()) {
		return failAccountLifecycle(
			"active teardown did not persist its final authorization snapshot");
	}
	if (!AccountEndpointRefreshWaitsForStoredProof(
			active, endpointRefreshDiscovery, finalKey)) {
		return failAccountLifecycle("restored Account did not keep requests "
									"paused until endpoint proof");
	}
	endpointRefreshDiscovery.close();

	const auto teardownFailureKey = RegressionAuthKey(0x33);
	active->mtp().dcPersistentKeyChanged(2, teardownFailureKey);
	qputenv(failureVariable.constData(), "1");
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after teardown-only authorization failure");
	}
	qunsetenv(failureVariable.constData());
	auto failedTeardown = FindAuthorizationBlockedAccount(domain);
	if (!failedTeardown
		|| !failedTeardown->mtp().config().blocked()
		|| !failedTeardown->local().mtpAuthorizationWriteFailed()) {
		return failAccountLifecycle(
			"active teardown-only failure did not block the next startup");
	}
	ResetLifecycleWriteCountsForRegressionTest();
	if (!failedTeardown->local().writeMtpAuthorizationFailure()) {
		return failAccountLifecycle(
			"could not rewrite the retained authorization failure marker");
	}
	const auto markerRewriteAttempts = GetLifecycleWriteCountsForRegressionTest();
	if (markerRewriteAttempts.authorizationSnapshot != 0
		|| markerRewriteAttempts.authorizationFailureMarker != 1
		|| markerRewriteAttempts.customServerBlockMarker != 0) {
		return failAccountLifecycle("authorization failure marker observer "
									"missed an identical-value rewrite");
	}
	ResetLifecycleWriteCountsForRegressionTest();
	auto blockedTeardownAttempts = LifecycleWriteCountsForRegressionTest();
	if (!RestartDomain(domain, &blockedTeardownAttempts)) {
		return failAccountLifecycle("could not restart after blocked teardown");
	}
	if (blockedTeardownAttempts.authorizationSnapshot != 0
		|| blockedTeardownAttempts.authorizationFailureMarker != 0
		|| blockedTeardownAttempts.customServerBlockMarker != 0) {
		return failAccountLifecycle(
			"blocked account teardown attempted an authorization or marker "
			"write");
	}
	failedTeardown = FindAuthorizationBlockedAccount(domain);
	if (!failedTeardown || !failedTeardown->mtp().config().blocked()
		|| !failedTeardown->local().mtpAuthorizationWriteFailed()) {
		return failAccountLifecycle(
			"blocked teardown changed its durable authorization state");
	}
	if (!failedTeardown->local().mtpAuthorizationDataExistsForRegressionTest()) {
		return failAccountLifecycle(
			"blocked teardown lost the prior authorization snapshot");
	}
	if (!Main::details::CommitServerForget(
			&failedTeardown->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4242,
			},
			[] {})) {
		return failAccountLifecycle(
			"could not Forget the blocked account after teardown");
	}
	if (failedTeardown->local().mtpAuthorizationDataExistsForRegressionTest()) {
		return failAccountLifecycle(
			"Forget left the prior authorization snapshot before restart");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not return to enrollment after teardown block");
	}
	auto unenrolled = not_null<Main::Account*>(
		domain.accounts().front().account.get());
	if (!unenrolled->mtp().dcOptions().unenrolled()
		|| unenrolled->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(unenrolled)
		|| unenrolled->local().checkServerCacheBinding(originalFingerprint,
													   4242)
			   != Storage::ServerCacheBindingStatus::Match) {
		return failAccountLifecycle(
			"Forget did not retain only the cache identity binding");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"paused teardown did not complete its restart");
	}
	unenrolled = not_null<Main::Account*>(
		domain.accounts().front().account.get());
	if (!unenrolled->mtp().dcOptions().unenrolled()
		|| unenrolled->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(unenrolled)) {
		return failAccountLifecycle(
			"paused teardown wrote authorization data or a failure marker");
	}

	if (!CacheMismatchWaitsForDestructiveConfirmation(
			unenrolled,
			RegressionOtherServerKey(),
			UserId(4242),
			originalFingerprint,
			4242)) {
		return failAccountLifecycle(
			"changed server fingerprint bypassed cache confirmation");
	}
	if (!PersistedCachePayloadMatches(
			unenrolled,
			cacheKey,
			cachePayload)) {
		return failAccountLifecycle(
			"declined fingerprint change damaged the cached payload");
	}
	if (!Main::details::CommitServerForget(
			&unenrolled->local(),
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4242,
			},
			[] {})
		|| !RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not reset the declined fingerprint change");
	}
	unenrolled = not_null<Main::Account*>(
		domain.accounts().front().account.get());
	if (!CacheMismatchWaitsForDestructiveConfirmation(
			unenrolled,
			originalKey,
			UserId(5252),
			originalFingerprint,
			4242)) {
		return failAccountLifecycle(
			"changed user id bypassed cache confirmation");
	}
	if (!PersistedCachePayloadMatches(
			unenrolled,
			cacheKey,
			cachePayload)) {
		return failAccountLifecycle(
			"declined user-id change damaged the cached payload");
	}
	if (!unenrolled->beginServerReenrollment(
			Main::details::ServerReenrollmentPrompt::DestructiveConfirmation,
			true)
		|| !unenrolled->local().serverReenrollmentPending()
		|| !RestartDomain(domain)) {
		return failAccountLifecycle(
			"confirmed identity change did not schedule destructive cleanup");
	}
	unenrolled = not_null<Main::Account*>(
		domain.accounts().front().account.get());
	if (!unenrolled->mtp().dcOptions().unenrolled()
		|| unenrolled->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(unenrolled)
		|| unenrolled->local().hasStoredCustomServer()
		|| unenrolled->local().customServerPinUnknown()
		|| unenrolled->local().checkServerCacheBinding(
			originalFingerprint,
			4242) != Storage::ServerCacheBindingStatus::None) {
		return failAccountLifecycle(
			"confirmed identity change did not discard the old cache binding");
	}

	// Resetting authorization from a session-value observer must tear down the
	// session that has just been published and remain fail-closed after
	// restart.
	const auto observerResetUser = UserId(5253);
	const auto observerResetBinding = Storage::ServerCacheBinding{
		.fingerprintKnown = true,
		.fingerprint = originalFingerprint,
		.userIdKnown = true,
		.userId = observerResetUser.bare,
	};
	auto observerResetAccount
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (!ConfigurePinnedServer(observerResetAccount, originalKey)
		|| !observerResetAccount->local().ensureServerCacheBinding(
			observerResetBinding)) {
		return failAccountLifecycle(
			"could not prepare observer-driven key-reset cancellation");
	}
	observerResetAccount->mtp().dcPersistentKeyChanged(2,
													   RegressionAuthKey(0x5D));
	Storage::details::Sync();
	observerResetAccount->setSessionUserId(observerResetUser);
	auto observerResetStarted = false;
	auto observerResetCompletion = false;
	auto observerResetResult = true;
	auto observerResetSubscription = rpl::lifetime();
	observerResetAccount->sessionValue()
		| rpl::filter([](Main::Session *session) { return session != nullptr; })
		| rpl::take(1)
		| rpl::on_next(
			[&](Main::Session *) {
				observerResetStarted = true;
				Tests::AccountLifecycleRegressionAccess::resetAuthorizationKeys(
					*observerResetAccount);
			},
			observerResetSubscription);
	observerResetAccount->createSessionAsync(
		RegressionUser(observerResetUser, true, QString()),
		std::make_unique<Main::SessionSettings>(), [&](bool created) {
			observerResetResult = created;
			observerResetCompletion = true;
		});
	if (!WaitForRegressionCondition([&] { return observerResetCompletion; })
		|| !observerResetStarted || observerResetResult
		|| observerResetAccount->sessionExists()) {
		return failAccountLifecycle(
			"observer-driven key reset retained the published session");
	}
	Storage::details::Sync();
	if (!observerResetAccount->local().mtpAuthorizationWriteFailed()) {
		return failAccountLifecycle(
			"observer-driven key reset did not persist its fail-closed marker");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after observer-driven key reset");
	}
	observerResetAccount
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (observerResetAccount->sessionExists()
		|| !HasNoAuthorizationState(observerResetAccount)
		|| !observerResetAccount->local().mtpAuthorizationWriteFailed()
		|| !observerResetAccount->mtp().config().blocked()) {
		return failAccountLifecycle(
			"observer-driven key reset restored a live or unblocked account");
	}
	if (!Main::details::CommitServerForget(&observerResetAccount->local(),
										   observerResetBinding, [] {})
		|| !RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not clear the observer-driven key-reset fixture");
	}

	// Re-enrollment keeps the same MTP and pin during the notification, so its
	// cancellation flag must prevent the publish tail from clearing the marker.
	const auto observerReenrollmentUser = observerResetUser;
	const auto observerReenrollmentBinding = observerResetBinding;
	auto observerReenrollmentAccount
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (!ConfigurePinnedServer(observerReenrollmentAccount, originalKey)
		|| !observerReenrollmentAccount->local().ensureServerCacheBinding(
			observerReenrollmentBinding)) {
		return failAccountLifecycle(
			"could not prepare observer-driven re-enrollment cancellation");
	}
	observerReenrollmentAccount->mtp().dcPersistentKeyChanged(
		2, RegressionAuthKey(0x5F));
	Storage::details::Sync();
	observerReenrollmentAccount->setSessionUserId(observerReenrollmentUser);
	auto observerReenrollmentStarted = false;
	auto observerReenrollmentCompletion = false;
	auto observerReenrollmentResult = true;
	auto observerReenrollmentSubscription = rpl::lifetime();
	observerReenrollmentAccount->sessionValue()
		| rpl::filter([](Main::Session *session) { return session != nullptr; })
		| rpl::take(1)
		| rpl::on_next(
			[&](Main::Session *) {
				observerReenrollmentStarted
					= observerReenrollmentAccount->beginServerReenrollment(
						Main::details::ServerReenrollmentPrompt::
							DestructiveConfirmation,
						true);
			},
			observerReenrollmentSubscription);
	observerReenrollmentAccount->createSessionAsync(
		RegressionUser(observerReenrollmentUser, true, QString()),
		std::make_unique<Main::SessionSettings>(), [&](bool created) {
			observerReenrollmentResult = created;
			observerReenrollmentCompletion = true;
		});
	if (!WaitForRegressionCondition(
			[&] { return observerReenrollmentCompletion; })
		|| !observerReenrollmentStarted || observerReenrollmentResult
		|| observerReenrollmentAccount->sessionExists()) {
		return failAccountLifecycle(
			"observer-driven re-enrollment retained the published session");
	}
	Storage::details::Sync();
	if (!observerReenrollmentAccount->local().mtpAuthorizationWriteFailed()
		|| !observerReenrollmentAccount->local().serverReenrollmentPending()) {
		return failAccountLifecycle("observer-driven re-enrollment did not "
									"retain its fail-closed state");
	}
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart after observer-driven re-enrollment");
	}
	observerReenrollmentAccount
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	if (observerReenrollmentAccount->sessionExists()
		|| !HasNoAuthorizationState(observerReenrollmentAccount)
		|| !observerReenrollmentAccount->mtp().dcOptions().unenrolled()
		|| observerReenrollmentAccount->local().hasStoredCustomServer()
		|| observerReenrollmentAccount->local().mtpAuthorizationWriteFailed()
		|| observerReenrollmentAccount->local().checkServerCacheBinding(
			   originalFingerprint, observerReenrollmentUser.bare)
			   != Storage::ServerCacheBindingStatus::None) {
		return failAccountLifecycle("observer-driven re-enrollment restored "
									"authorization or its old pin");
	}

	unenrolled
		= not_null<Main::Account *>(domain.accounts().front().account.get());
	unenrolled->local().writeCustomServerBlocked(false);
	if (!RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restart the synthetic blocked account");
	}
	auto blockedWithoutAuthorizationFailure = not_null<Main::Account*>(
		domain.accounts().front().account.get());
	if (!blockedWithoutAuthorizationFailure->mtp().config().blocked()
		|| blockedWithoutAuthorizationFailure->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(blockedWithoutAuthorizationFailure)
		|| !blockedWithoutAuthorizationFailure->local().hasStoredCustomServer()
		|| blockedWithoutAuthorizationFailure->local().customServerPinUnknown()) {
		return failAccountLifecycle("blocked startup did not retain its "
									"existing marker and empty auth state");
	}
	ResetLifecycleWriteCountsForRegressionTest();
	qputenv(failureVariable.constData(), "1");
	const auto authorizationAttemptFailed =
		!blockedWithoutAuthorizationFailure->local().writeMtpAuthorization();
	qunsetenv(failureVariable.constData());
	const auto authorizationAttempts = GetLifecycleWriteCountsForRegressionTest();
	if (!authorizationAttemptFailed
		|| authorizationAttempts.authorizationSnapshot != 1
		|| authorizationAttempts.authorizationFailureMarker != 0
		|| authorizationAttempts.customServerBlockMarker != 0
		|| blockedWithoutAuthorizationFailure->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(blockedWithoutAuthorizationFailure)) {
		return failAccountLifecycle(
			"authorization snapshot observer missed an isolated write attempt");
	}
	ResetLifecycleWriteCountsForRegressionTest();
	blockedWithoutAuthorizationFailure->local().writeCustomServerBlocked(false);
	const auto markerAttempts = GetLifecycleWriteCountsForRegressionTest();
	if (markerAttempts.authorizationSnapshot != 0
		|| markerAttempts.authorizationFailureMarker != 0
		|| markerAttempts.customServerBlockMarker != 1
		|| !blockedWithoutAuthorizationFailure->local().hasStoredCustomServer()) {
		return failAccountLifecycle(
			"block marker observer missed an identical-value rewrite");
	}
	ResetLifecycleWriteCountsForRegressionTest();
	auto teardownAttempts = LifecycleWriteCountsForRegressionTest();
	if (!RestartDomain(domain, &teardownAttempts)) {
		return failAccountLifecycle(
			"blocked teardown did not complete its restart");
	}
	if (teardownAttempts.authorizationSnapshot != 0
		|| teardownAttempts.authorizationFailureMarker != 0
		|| teardownAttempts.customServerBlockMarker != 0) {
		return failAccountLifecycle("blocked account teardown attempted an "
									"authorization or marker write");
	}
	blockedWithoutAuthorizationFailure = not_null<Main::Account*>(
		domain.accounts().front().account.get());
	if (!blockedWithoutAuthorizationFailure->mtp().config().blocked()
		|| blockedWithoutAuthorizationFailure->local().mtpAuthorizationWriteFailed()
		|| !HasNoAuthorizationState(blockedWithoutAuthorizationFailure)) {
		return failAccountLifecycle(
			"blocked teardown wrote authorization data or a failure marker");
	}
	if (!Main::details::CommitServerForget(
			&blockedWithoutAuthorizationFailure->local(),
			kSyntheticStockCacheBindingForRegression, [] {})
		|| blockedWithoutAuthorizationFailure->local().hasStoredCustomServer()
		|| blockedWithoutAuthorizationFailure->local().customServerPinUnknown()
		|| !blockedWithoutAuthorizationFailure->local()
				.writeMtpAuthorizationFailure()
		|| !RestartDomain(domain)) {
		return failAccountLifecycle(
			"could not restore a blocked account without custom-pin metadata");
	}
	const auto restoredBlocked = FindAuthorizationBlockedAccount(domain);
	if (!restoredBlocked || !restoredBlocked->mtp().config().blocked()
		|| restoredBlocked->sessionExists()
		|| !restoredBlocked->local().mtpAuthorizationWriteFailed()
		|| restoredBlocked->local().hasStoredCustomServer()
		|| restoredBlocked->local().customServerPinUnknown()) {
		return failAccountLifecycle(
			"restored blocked account retained custom-pin metadata");
	}
	if (!PrepareSyntheticStockAccountForRegression(restoredBlocked)) {
		return failAccountLifecycle(
			"could not reset the synthetic account after blocked-state checks");
	}

	// Logging out from a session-value notification must still cancel the
	// publishing attempt and persist its fail-closed marker.
	auto reentrantLogoutAccount = std::make_unique<Main::Account>(
		&domain, u"lifecycle-reentrant-logout"_q, 0);
	reentrantLogoutAccount->prepareToStartAdded(
		restoredBlocked->local().peekLegacyLocalKey());
	reentrantLogoutAccount->start(
		std::make_unique<MTP::Config>(MTP::Environment::Production));
	reentrantLogoutAccount->mtp().stopForServerEnrollment();
	if (!ConfigurePinnedServer(
			not_null<Main::Account *>(reentrantLogoutAccount.get()),
			originalKey)
		|| !reentrantLogoutAccount->local().ensureServerCacheBinding(
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4252,
			})) {
		return failAccountLifecycle(
			"could not prepare the reentrant logout account");
	}
	reentrantLogoutAccount->mtp().dcPersistentKeyChanged(
		2, RegressionAuthKey(0x5F));
	Storage::details::Sync();
	reentrantLogoutAccount->setSessionUserId(UserId(4252));
	auto reentrantLogoutCompletion = false;
	auto reentrantLogoutResult = true;
	ResetLifecycleWriteCountsForRegressionTest();
	auto reentrantLogoutSubscription = rpl::lifetime();
	reentrantLogoutAccount->sessionValue()
		| rpl::filter([](Main::Session *session) { return session != nullptr; })
		| rpl::take(1)
		| rpl::on_next(
			[&](Main::Session *) { reentrantLogoutAccount->forcedLogOut(); },
			reentrantLogoutSubscription);
	reentrantLogoutAccount->createSessionAsync(
		RegressionUser(UserId(4252), true, QString()),
		std::make_unique<Main::SessionSettings>(), [&](bool created) {
			reentrantLogoutResult = created;
			reentrantLogoutCompletion = true;
		});
	if (!WaitForRegressionCondition([&] { return reentrantLogoutCompletion; })
		|| reentrantLogoutResult || reentrantLogoutAccount->sessionExists()) {
		return failAccountLifecycle(
			"reentrant logout did not cancel session publication");
	}
	Storage::details::Sync();
	// The write-ahead intent and reentrant cancellation each record a marker.
	if (!reentrantLogoutAccount->local().mtpAuthorizationWriteFailed()
		|| GetLifecycleWriteCountsForRegressionTest().authorizationFailureMarker
			   != 2) {
		return failAccountLifecycle(
			"reentrant logout skipped the authorization failure marker");
	}
	reentrantLogoutAccount.reset();

	// User logout is asynchronous, so the publish tail must leave the session
	// alive until loggedOut() can run its full local-data teardown.
	auto reentrantUserLogoutAccount = std::make_unique<Main::Account>(
		&domain, u"lifecycle-reentrant-user-logout"_q, 0);
	reentrantUserLogoutAccount->prepareToStartAdded(
		restoredBlocked->local().peekLegacyLocalKey());
	reentrantUserLogoutAccount->start(
		std::make_unique<MTP::Config>(MTP::Environment::Production));
	reentrantUserLogoutAccount->mtp().stopForServerEnrollment();
	const auto userLogoutCacheKey = Storage::Cache::Key{
		0x5245454e54524c47ULL,
		0x555345524c4f474fULL,
	};
	const auto userLogoutCachePayload
		= QByteArray("reentrant user logout cache payload");
	if (!ConfigurePinnedServer(
			not_null<Main::Account *>(reentrantUserLogoutAccount.get()),
			originalKey)
		|| !reentrantUserLogoutAccount->local().ensureServerCacheBinding(
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4250,
			})
		|| !WriteCachePayload(
			not_null<Main::Account *>(reentrantUserLogoutAccount.get()),
			userLogoutCacheKey, userLogoutCachePayload)
		|| !PersistedCachePayloadMatches(
			not_null<Main::Account *>(reentrantUserLogoutAccount.get()),
			userLogoutCacheKey, userLogoutCachePayload)) {
		return failAccountLifecycle(
			"could not prepare user-logout local-data teardown coverage");
	}
	reentrantUserLogoutAccount->mtp().dcPersistentKeyChanged(
		2, RegressionAuthKey(0x5D));
	Storage::details::Sync();
	reentrantUserLogoutAccount->setSessionUserId(UserId(4250));
	auto reentrantUserLogoutPublished = false;
	auto reentrantUserLogoutFinished = false;
	auto reentrantUserLogoutCompletion = false;
	auto reentrantUserLogoutResult = true;
	auto reentrantUserLogoutSubscription = rpl::lifetime();
	reentrantUserLogoutAccount->sessionValue()
		| rpl::on_next(
			[&](Main::Session *session) {
				if (session) {
					reentrantUserLogoutPublished = true;
					reentrantUserLogoutAccount->logOut();
				} else if (reentrantUserLogoutPublished) {
					reentrantUserLogoutFinished = true;
				}
			},
			reentrantUserLogoutSubscription);
	reentrantUserLogoutAccount->createSessionAsync(
		RegressionUser(UserId(4250), true, QString()),
		std::make_unique<Main::SessionSettings>(), [&](bool created) {
			reentrantUserLogoutResult = created;
			reentrantUserLogoutCompletion = true;
		});
	if (!WaitForRegressionCondition([&] {
			return reentrantUserLogoutCompletion && reentrantUserLogoutFinished;
		})
		|| !reentrantUserLogoutPublished || reentrantUserLogoutResult
		|| reentrantUserLogoutAccount->sessionExists()
		|| reentrantUserLogoutAccount->loggingOut()) {
		return failAccountLifecycle(
			"reentrant user logout skipped or stalled its session teardown");
	}
	Storage::details::Sync();
	const auto userIdAfterLogout
		= reentrantUserLogoutAccount->local()
			  .storedMtpAuthorizationUserIdForRegressionTest();
	if (PersistedCachePayloadMatches(
			not_null<Main::Account *>(reentrantUserLogoutAccount.get()),
			userLogoutCacheKey, userLogoutCachePayload)
		|| (userIdAfterLogout && *userIdAfterLogout == 4250)) {
		return failAccountLifecycle(
			"user logout skipped local cache or authorization cleanup");
	}
	reentrantUserLogoutAccount.reset();

	// A session-value subscriber can synchronously destroy its account while
	// publication is notifying observers. The completion must use the pending
	// attempt after reacquiring the account's weak pointer.
	auto reentrantAccount = std::make_unique<Main::Account>(
		&domain, u"lifecycle-reentrant-publication"_q, 0);
	reentrantAccount->prepareToStartAdded(
		restoredBlocked->local().peekLegacyLocalKey());
	reentrantAccount->start(
		std::make_unique<MTP::Config>(MTP::Environment::Production));
	reentrantAccount->mtp().stopForServerEnrollment();
	if (!ConfigurePinnedServer(
			not_null<Main::Account *>(reentrantAccount.get()), originalKey)
		|| !reentrantAccount->local().ensureServerCacheBinding(
			Storage::ServerCacheBinding{
				.fingerprintKnown = true,
				.fingerprint = originalFingerprint,
				.userIdKnown = true,
				.userId = 4251,
			})) {
		return failAccountLifecycle(
			"could not prepare the reentrant publication account");
	}
	reentrantAccount->mtp().dcPersistentKeyChanged(2, RegressionAuthKey(0x5E));
	Storage::details::Sync();
	reentrantAccount->setSessionUserId(UserId(4251));
	auto reentrantDestroyedOnPublish = false;
	auto reentrantCompletion = false;
	auto reentrantResult = true;
	const auto reentrantWeak = base::make_weak(reentrantAccount.get());
	auto reentrantSubscription = rpl::lifetime();
	reentrantAccount->sessionValue() | rpl::filter([](Main::Session *session) {
		return (session != nullptr);
	}) | rpl::take(1)
		| rpl::on_next(
			[&](Main::Session *) {
				reentrantDestroyedOnPublish = true;
				reentrantAccount.reset();
			},
			reentrantSubscription);
	reentrantAccount->createSessionAsync(
		RegressionUser(UserId(4251), true, QString()),
		std::make_unique<Main::SessionSettings>(), [&](bool created) {
			reentrantResult = created;
			reentrantCompletion = true;
		});
	if (!WaitForRegressionCondition([&] { return reentrantCompletion; })
		|| !reentrantDestroyedOnPublish || !reentrantWeak.empty()
		|| reentrantResult) {
		return failAccountLifecycle("session publication did not survive "
									"reentrant account destruction");
	}
	Storage::details::Sync();

	nativeLifecycleResults->Report("account-authorization-lifecycle", true);
	ReportCallRegressionCheckpoint("account lifecycle setup complete");
	return StartChatParticipantsRegression(
		domain, fixtures, std::move(nativeLifecycleResults), std::move(done));
}

constexpr auto kDesktopScalePageSize = 100;
constexpr auto kDesktopScaleThumbnailReads = 100;
constexpr auto kDesktopScaleContactTrials = 3;
constexpr auto kDesktopScaleContactLookupsPerSample = 1'000;
constexpr auto kDesktopScaleUpdateCount = 1'000;
constexpr auto kDesktopScaleUpdateMessageBase = 2'000'000;
constexpr auto kDesktopScaleInterleavedMessageId = 3'000'000;

[[nodiscard]] constexpr std::optional<quint64>
SumDesktopScaleStalls(std::initializer_list<std::optional<quint64>> counts) {
	auto total = quint64(0);
	for (const auto count : counts) {
		if (!count) {
			return std::nullopt;
		}
		total += *count;
	}
	return total;
}

static_assert(!SumDesktopScaleStalls({std::nullopt,
									  std::optional<quint64>(0)}));

struct DesktopScaleActionSample {
	std::optional<qint64> nanoseconds;
	std::optional<quint64> mainThreadStepsOverBudget;
	bool passed = false;
};

void SettleDesktopScaleWatchdog() {
	auto loop = QEventLoop();
	QTimer::singleShot(80, &loop, &QEventLoop::quit);
	loop.exec();
}

struct DesktopScaleFsSample final : DesktopScaleActionSample {
	std::optional<quint64> directoryEnumerations;
};

struct DesktopScaleCacheSamples final {
	DesktopScaleFsSample one;
	DesktopScaleFsSample hundred;
};

template <typename Action>
[[nodiscard]] DesktopScaleActionSample
MeasureDesktopScaleAction(Action action) {
	SettleDesktopScaleWatchdog();
	const auto stallsBefore = Core::UiStallWatchdog::StallCount();
	auto timer = QElapsedTimer();
	timer.start();
	const auto passed = action();
	const auto nanoseconds = timer.nsecsElapsed();
	SettleDesktopScaleWatchdog();
	const auto stalls = Core::UiStallWatchdog::StallCount() - stallsBefore;
	return {
		.nanoseconds = nanoseconds,
		.mainThreadStepsOverBudget = stalls,
		.passed = passed,
	};
}

template <typename Request, typename Action>
[[nodiscard]] DesktopScaleActionSample ApplyDesktopScaleResponse(
	ChannelSaveRequestCapture &capture, uint32 expectedConstructor,
	const typename Request::ResponseType &result, Action action,
	Fn<void()> beforeAction = {}, Fn<void()> afterAction = {}) {
	const auto request
		= std::find_if(capture.requests.begin(), capture.requests.end(),
					   [=](const auto &entry) {
						   return !entry.body.isEmpty()
								  && (static_cast<uint32>(entry.body.front())
									  == expectedConstructor);
					   });
	const auto requestCount
		= std::count_if(capture.requests.begin(), capture.requests.end(),
						[=](const auto &entry) {
							return !entry.body.isEmpty()
								   && (static_cast<uint32>(entry.body.front())
									   == expectedConstructor);
						});
	if (requestCount != 1 || request == capture.requests.end()
		|| !request->callbacks.done) {
		std::fprintf(stderr,
					 "Desktop scale check failed: expected one request with "
					 "constructor 0x%08x, found %d.\n",
					 expectedConstructor, int(requestCount));
		return {};
	}
	auto response = MTP::Response();
	response.requestId = request->id;
	result.write(response.reply);
	auto done = std::move(request->callbacks.done);
	capture.requests.erase(request);
	return MeasureDesktopScaleAction([&] {
		if (beforeAction) {
			beforeAction();
		}
		const auto finish = gsl::finally([&] {
			if (afterAction) {
				afterAction();
			}
		});
		return done(response) && action();
	});
}

[[nodiscard]] bool DesktopScaleDialogsWithinAbsoluteBudget(
	const DesktopScaleActionSample &one,
	const DesktopScaleActionSample &hundred) {
	return one.nanoseconds && (*one.nanoseconds > 0) && hundred.nanoseconds
		   && (*hundred.nanoseconds <= 50'000'000)
		   && hundred.mainThreadStepsOverBudget
		   && (*hundred.mainThreadStepsOverBudget == 0);
}

[[nodiscard]] bool DesktopScaleUpdateBurstMeasurementsValid(
	const DesktopScaleActionSample &one,
	const DesktopScaleActionSample &hundred) {
	return one.nanoseconds && (*one.nanoseconds > 0) && hundred.nanoseconds
		   && (*hundred.nanoseconds > 0) && one.mainThreadStepsOverBudget
		   && (*one.mainThreadStepsOverBudget == 0)
		   && hundred.mainThreadStepsOverBudget
		   && (*hundred.mainThreadStepsOverBudget == 0);
}

[[nodiscard]] MTPUser DesktopScaleUser(UserId id, QString firstName,
									   bool contact, bool withPhone = false,
									   QString lastName = QString(),
									   QString username = QString()) {
	const auto flags
		= MTPDuser::Flag::f_first_name
		  | (!lastName.isEmpty() ? MTPDuser::Flag::f_last_name
								 : MTPDuser::Flag())
		  | (!username.isEmpty() ? MTPDuser::Flag::f_username
								 : MTPDuser::Flag())
		  | (withPhone ? MTPDuser::Flag::f_phone : MTPDuser::Flag())
		  | (contact ? MTPDuser::Flag::f_contact : MTPDuser::Flag());
	const auto phone
		= withPhone ? MTP_string(QString::number(id.bare)) : MTPstring();
	return MTP_user(
		MTP_flags(flags), MTP_long(id.bare), MTPlong(),
		MTP_string(std::move(firstName)), MTP_string(std::move(lastName)),
		MTP_string(std::move(username)), phone, MTPUserProfilePhoto(),
		MTPUserStatus(), MTPint(), MTP_vector<MTPRestrictionReason>(0),
		MTPstring(), MTPstring(), MTPEmojiStatus(), MTP_vector<MTPUsername>(0),
		MTPRecentStory(), MTPPeerColor(), MTPPeerColor(), MTPint(), MTPlong(),
		MTPlong(), MTPlong());
}

[[nodiscard]] auto DesktopScaleNotifySettings() {
	return MTP_peerNotifySettings(
		MTP_flags(MTPDpeerNotifySettings::Flags()), MTP_boolFalse(),
		MTP_boolFalse(), MTP_int(0), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault(),
		MTP_boolFalse(), MTP_boolFalse(), MTP_notificationSoundDefault(),
		MTP_notificationSoundDefault(), MTP_notificationSoundDefault());
}

[[nodiscard]] MTPDialog DesktopScaleDialog(UserId userId, bool pinned = false,
										   int unreadCount = 0,
										   int folderId = 0,
										   int topMessageId = 1) {
	auto flags = MTPDdialog::Flags();
	if (pinned) {
		flags |= MTPDdialog::Flag::f_pinned;
	}
	if (folderId) {
		flags |= MTPDdialog::Flag::f_folder_id;
	}
	const auto notifySettings = DesktopScaleNotifySettings();
	return MTP_dialog(MTP_flags(flags), peerToMTP(peerFromUser(userId)),
					  MTP_int(topMessageId), MTP_int(0), MTP_int(0),
					  MTP_int(unreadCount), MTP_int(0), MTP_int(0), MTP_int(0),
					  notifySettings, MTPint(), MTPDraftMessage(),
					  folderId ? MTP_int(folderId) : MTPint(), MTPint());
}

[[nodiscard]] MTPMessage DesktopScaleMessage(UserId userId, int messageId = 1,
											 int date = 1) {
	return MTP_message(
		MTP_flags(MTPDmessage::Flag::f_from_id), MTP_int(messageId),
		peerToMTP(peerFromUser(userId)), MTPint(), MTPstring(),
		peerToMTP(peerFromUser(userId)), MTPPeer(), MTPMessageFwdHeader(),
		MTP_long(0), MTPlong(), MTPPeer(), MTPMessageReplyHeader(),
		MTP_int(date), MTP_string(u"desktop scale check"_q),
		MTP_messageMediaEmpty(), MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>(), MTP_int(0), MTP_int(0),
		MTPMessageReplies(), MTP_int(0), MTPstring(), MTPlong(),
		MTPMessageReactions(), MTPVector<MTPRestrictionReason>(), MTP_int(0),
		MTPint(), MTPlong(), MTPFactCheck(), MTPint(), MTPlong(),
		MTPSuggestedPost(), MTPint(), MTPstring(), MTPRichMessage());
}

[[nodiscard]] QVector<MTPUser> DesktopScaleUsers(UserId firstId, int count,
												 bool contacts,
												 bool withPhone = false) {
	auto users = QVector<MTPUser>();
	users.reserve(count);
	for (auto i = 0; i != count; ++i) {
		const auto firstName
			= contacts ? u"Scale Contact %1"_q.arg(i, 5, 10, QChar('0'))
					   : u"Scale Peer %1"_q.arg(i, 5, 10, QChar('0'));
		users.push_back(DesktopScaleUser(UserId(firstId.bare + i), firstName,
										 contacts, withPhone));
	}
	return users;
}

[[nodiscard]] QVector<MTPDialog> DesktopScaleDialogs(UserId firstId, int count,
													 bool withListState = false,
													 int archivedCount = 0) {
	auto dialogs = QVector<MTPDialog>();
	dialogs.reserve(count);
	for (auto i = 0; i != count; ++i) {
		dialogs.push_back(DesktopScaleDialog(
			UserId(firstId.bare + i), withListState && (i == 0),
			withListState && (i == 2) ? 3 : 0,
			withListState
					&& ((i == 1)
						|| ((archivedCount > 0) && (i <= archivedCount)))
				? Data::Folder::kId
				: 0));
	}
	return dialogs;
}

struct DesktopScaleHistoryState final {
	History *history = nullptr;
	Data::Folder *folder = nullptr;
	int unreadCount = 0;
	MsgId previewId = 0;
	bool pinned = false;
	bool muted = false;
};

struct DesktopScaleChatListState final {
	std::vector<Dialogs::Key> order;
	std::vector<Dialogs::Key> pinned;
	std::vector<DesktopScaleHistoryState> histories;
	Dialogs::UnreadState unread;
};

[[nodiscard]] DesktopScaleChatListState
DesktopScaleChatListSnapshot(const Dialogs::MainList &list) {
	auto result = DesktopScaleChatListState();
	result.unread = list.unreadState();
	for (const auto &row : list.indexed()->all()) {
		result.order.push_back(row->key());
		if (const auto history = row->history()) {
			result.histories.push_back({
				.history = history,
				.folder = history->folder(),
				.unreadCount = history->unreadCount(),
				.previewId = history->chatListMessage()
								 ? history->chatListMessage()->id
								 : MsgId(),
				.pinned = history->isPinnedDialog(FilterId()),
				.muted = history->muted(),
			});
		}
	}
	for (const auto &key : list.pinned()->order()) {
		result.pinned.push_back(key);
	}
	return result;
}

[[nodiscard]] uint64 DesktopScaleDialogId(Dialogs::Key key) {
	const auto history = key.history();
	return history ? history->peer->id.value : 0;
}

void DesktopScalePrintDialogOrderMismatch(
	const char *listName, const char *property,
	const std::vector<Dialogs::Key> &expected,
	const std::vector<Dialogs::Key> &actual) {
	auto index = 0;
	while ((index < expected.size()) && (index < actual.size())
		   && (expected[index] == actual[index])) {
		++index;
	}
	const auto expectedId
		= (index < expected.size()) ? DesktopScaleDialogId(expected[index]) : 0;
	const auto actualId
		= (index < actual.size()) ? DesktopScaleDialogId(actual[index]) : 0;
	std::fprintf(stderr,
				 "Desktop scale state mismatch: list=%s property=%s index=%llu "
				 "expected_dialog=%llu actual_dialog=%llu.\n",
				 listName, property, static_cast<unsigned long long>(index),
				 static_cast<unsigned long long>(expectedId),
				 static_cast<unsigned long long>(actualId));
}

[[nodiscard]] bool DesktopScaleDialogOrderMatches(
	const char *listName, const std::vector<Dialogs::Key> &expected,
	const std::vector<Dialogs::Key> &actual, bool allowNewRows) {
	auto actualExisting = std::vector<Dialogs::Key>();
	if (allowNewRows) {
		for (const auto &key : actual) {
			if (ranges::contains(expected, key)) {
				actualExisting.push_back(key);
			}
		}
	} else {
		actualExisting = actual;
	}
	if (expected == actualExisting) {
		return true;
	}
	DesktopScalePrintDialogOrderMismatch(listName, "order", expected,
										 actualExisting);
	return false;
}

[[nodiscard]] const char *
DesktopScaleUnreadStateDifference(const Dialogs::UnreadState &expected,
								  const Dialogs::UnreadState &actual,
								  int *expectedValue, int *actualValue) {
	const auto check = [&](const char *name, int left, int right) {
		if (left != right) {
			*expectedValue = left;
			*actualValue = right;
			return name;
		}
		return static_cast<const char *>(nullptr);
	};
	auto field = check("messages", expected.messages, actual.messages);
	field = field ? field
				  : check("messagesMuted", expected.messagesMuted,
						  actual.messagesMuted);
	field = field ? field : check("chats", expected.chats, actual.chats);
	field = field ? field
				  : check("chatsMuted", expected.chatsMuted, actual.chatsMuted);
	field = field ? field : check("marks", expected.marks, actual.marks);
	field = field ? field
				  : check("marksMuted", expected.marksMuted, actual.marksMuted);
	field = field ? field
				  : check("reactions", expected.reactions, actual.reactions);
	field = field ? field
				  : check("reactionsMuted", expected.reactionsMuted,
						  actual.reactionsMuted);
	field
		= field ? field : check("mentions", expected.mentions, actual.mentions);
	field = field ? field : check("polls", expected.polls, actual.polls);
	field = field ? field
				  : check("pollsMuted", expected.pollsMuted, actual.pollsMuted);
	field = field ? field : check("known", expected.known, actual.known);
	return field;
}

[[nodiscard]] bool DesktopScaleChatListStatePreserved(
	const DesktopScaleChatListState &before, const Dialogs::MainList &now,
	bool allowNewRows, const char *listName, bool checkOrder = true) {
	const auto after = DesktopScaleChatListSnapshot(now);
	if (checkOrder
		&& !DesktopScaleDialogOrderMatches(listName, before.order, after.order,
										   allowNewRows)) {
		return false;
	}
	for (const auto &state : before.histories) {
		const auto dialogId = state.history->peer->id.value;
		const auto actualFolder = state.history->folder();
		if (actualFolder != state.folder) {
			std::fprintf(
				stderr,
				"Desktop scale state mismatch: list=%s property=folder "
				"dialog=%llu expected=%d actual=%d.\n",
				listName, static_cast<unsigned long long>(dialogId),
				state.folder ? state.folder->id() : 0,
				actualFolder ? actualFolder->id() : 0);
			return false;
		}
		const auto actualUnreadCount = state.history->unreadCount();
		if (actualUnreadCount != state.unreadCount) {
			std::fprintf(
				stderr,
				"Desktop scale state mismatch: list=%s property=unread "
				"dialog=%llu expected=%d actual=%d.\n",
				listName, static_cast<unsigned long long>(dialogId),
				state.unreadCount, actualUnreadCount);
			return false;
		}
		const auto actualPinned = state.history->isPinnedDialog(FilterId());
		if (actualPinned != state.pinned) {
			std::fprintf(
				stderr,
				"Desktop scale state mismatch: list=%s property=pinned "
				"dialog=%llu expected=%d actual=%d.\n",
				listName, static_cast<unsigned long long>(dialogId),
				int(state.pinned), int(actualPinned));
			return false;
		}
	}
	if (before.pinned != after.pinned) {
		DesktopScalePrintDialogOrderMismatch(listName, "pinned", before.pinned,
											 after.pinned);
		return false;
	}
	if (!allowNewRows && (before.histories.size() != after.histories.size())) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=%s property=order "
					 "expected_histories=%llu actual_histories=%llu.\n",
					 listName,
					 static_cast<unsigned long long>(before.histories.size()),
					 static_cast<unsigned long long>(after.histories.size()));
		return false;
	}
	auto expectedUnread = 0;
	auto actualUnread = 0;
	if (const auto field = DesktopScaleUnreadStateDifference(
			before.unread, after.unread, &expectedUnread, &actualUnread)) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=%s property=unread "
					 "field=%s expected=%d actual=%d first_dialog=none.\n",
					 listName, field, expectedUnread, actualUnread);
		return false;
	}
	return true;
}

[[nodiscard]] bool DesktopScaleUpdateBurstStateMatches(
	const DesktopScaleChatListState &before, const Dialogs::MainList &now,
	UserId firstId, int dialogCount, int updateCount = kDesktopScaleUpdateCount,
	bool includeInterleaved = true) {
	const auto after = DesktopScaleChatListSnapshot(now);
	const auto affectedCount = std::min(dialogCount, updateCount);
	const auto historyFor = [&](int index) -> History * {
		const auto peerId = firstId.bare + index;
		const auto i
			= ranges::find_if(before.histories, [&](const auto &state) {
				  return state.history->peer->id.value == peerId;
			  });
		return (i == end(before.histories)) ? nullptr : i->history;
	};
	const auto latestBurstIndex = [&](int index) {
		return index + ((updateCount - 1 - index) / dialogCount) * dialogCount;
	};
	auto updated = std::vector<std::pair<int, int>>();
	for (auto index = 0; index != affectedCount; ++index) {
		updated.emplace_back(latestBurstIndex(index), index);
	}
	ranges::sort(updated, std::greater<>());
	auto expectedOrder = std::vector<Dialogs::Key>();
	expectedOrder.reserve(before.order.size());
	const auto firstHistory = historyFor(0);
	if (!firstHistory) {
		return false;
	}
	if (includeInterleaved) {
		expectedOrder.push_back(Dialogs::Key(firstHistory));
	}
	for (const auto &entry : updated) {
		const auto index = entry.second;
		if (!includeInterleaved || index != 0) {
			const auto history = historyFor(index);
			if (!history) {
				return false;
			}
			expectedOrder.push_back(Dialogs::Key(history));
		}
	}
	for (const auto &key : before.order) {
		const auto id = DesktopScaleDialogId(key);
		if ((id < uint64(firstId.bare))
			|| (id >= uint64(firstId.bare + affectedCount))) {
			expectedOrder.push_back(key);
		}
	}
	if (!DesktopScaleDialogOrderMatches("updates.getDifference", expectedOrder,
										after.order, false)) {
		return false;
	}
	auto expectedUnread = before.unread;
	expectedUnread.messages += updateCount + int(includeInterleaved);
	for (const auto &state : before.histories) {
		const auto dialogId = state.history->peer->id.value;
		const auto index = int(dialogId - firstId.bare);
		const auto burstCount
			= (index >= 0 && index < affectedCount)
				  ? ((updateCount - 1 - index) / dialogCount) + 1
				  : 0;
		const auto interleavedCount
			= (includeInterleaved && (index == 0)) ? 1 : 0;
		const auto newUnreadCount = burstCount + interleavedCount;
		expectedUnread.messagesMuted += state.muted ? newUnreadCount : 0;
		if (!state.unreadCount && newUnreadCount) {
			++expectedUnread.chats;
			if (state.muted) {
				++expectedUnread.chatsMuted;
			}
		}
		const auto expectedUnreadCount
			= state.unreadCount + burstCount + interleavedCount;
		if (state.history->unreadCount() != expectedUnreadCount) {
			std::fprintf(
				stderr,
				"Desktop scale state mismatch: list=updates.getDifference "
				"property=unread dialog=%llu expected=%d actual=%d.\n",
				static_cast<unsigned long long>(dialogId), expectedUnreadCount,
				state.history->unreadCount());
			return false;
		}
		auto expectedPreview = state.previewId;
		if (burstCount) {
			expectedPreview = MsgId(kDesktopScaleUpdateMessageBase
									+ latestBurstIndex(index));
		}
		if (interleavedCount) {
			expectedPreview = MsgId(kDesktopScaleInterleavedMessageId);
		}
		const auto actualPreview = state.history->chatListMessage();
		if ((actualPreview ? actualPreview->id : MsgId()) != expectedPreview) {
			std::fprintf(
				stderr,
				"Desktop scale state mismatch: list=updates.getDifference "
				"property=last-message dialog=%llu expected=%lld "
				"actual=%lld.\n",
				static_cast<unsigned long long>(dialogId),
				static_cast<long long>(expectedPreview.bare),
				static_cast<long long>(actualPreview ? actualPreview->id.bare
													 : 0));
			return false;
		}
	}
	auto expectedUnreadValue = 0;
	auto actualUnreadValue = 0;
	const auto actualUnreadDifference = DesktopScaleUnreadStateDifference(
		expectedUnread, after.unread, &expectedUnreadValue, &actualUnreadValue);
	if (actualUnreadDifference) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=updates.getDifference "
					 "property=unread field=%s expected=%d actual=%d.\n",
					 actualUnreadDifference, expectedUnreadValue,
					 actualUnreadValue);
		return false;
	}
	return true;
}

[[nodiscard]] int DesktopScaleHistoryCount(const Dialogs::MainList &list) {
	auto result = 0;
	for (const auto &row : list.indexed()->all()) {
		result += (row->history() != nullptr);
	}
	return result;
}

template <typename Rows>
[[nodiscard]] std::vector<PeerId>
DesktopScalePageOrder(const Rows &list, const std::vector<PeerId> &pagePeers) {
	auto result = std::vector<PeerId>();
	for (const auto &row : list) {
		if (const auto history = row->history()) {
			if (ranges::contains(pagePeers, history->peer->id)) {
				result.push_back(history->peer->id);
			}
		}
	}
	return result;
}

void DesktopScalePrintPeerOrderMismatch(const char *listName,
										const std::vector<PeerId> &expected,
										const std::vector<PeerId> &actual) {
	auto index = size_t(0);
	while ((index < expected.size()) && (index < actual.size())
		   && (expected[index] == actual[index])) {
		++index;
	}
	const auto expectedId
		= (index < expected.size()) ? expected[index].value : 0;
	const auto actualId = (index < actual.size()) ? actual[index].value : 0;
	std::fprintf(
		stderr,
		"Desktop scale state mismatch: list=%s property=order index=%llu "
		"expected_dialog=%llu actual_dialog=%llu.\n",
		listName, static_cast<unsigned long long>(index),
		static_cast<unsigned long long>(expectedId),
		static_cast<unsigned long long>(actualId));
}

[[nodiscard]] QVector<MTPMessage>
DesktopScaleMessages(UserId firstId, int count, int date = 1) {
	auto messages = QVector<MTPMessage>();
	messages.reserve(count);
	for (auto i = 0; i != count; ++i) {
		messages.push_back(
			DesktopScaleMessage(UserId(firstId.bare + i), 1, date));
	}
	return messages;
}

[[nodiscard]] MTPPhoto DesktopScalePhoto(int64 id) {
	return MTP_photo(
		MTP_flags(0), MTP_long(id), MTP_long(0), MTP_bytes(), MTP_int(1),
		MTP_vector<MTPPhotoSize>({MTP_photoSize(MTP_string("s"), MTP_int(160),
												MTP_int(120), MTP_int(1))}),
		MTPVector<MTPVideoSize>(), MTP_int(1));
}

[[nodiscard]] MTPMessage DesktopScaleTimelineMessage(PeerId peerId,
													 UserId senderId,
													 MsgId messageId, int date,
													 bool withMedia = false) {
	const auto media = [&] {
		if (!withMedia) {
			return MTP_messageMediaEmpty();
		} else if (messageId.bare % 2) {
			return MTP_messageMediaPhoto(
				MTP_flags(MTPDmessageMediaPhoto::Flag::f_photo),
				DesktopScalePhoto(100'000'000 + messageId.bare), MTPint(),
				MTPDocument());
		}
		return MTP_messageMediaDocument(
			MTP_flags(MTPDmessageMediaDocument::Flag::f_document),
			RegressionReactionDocument(200'000'000 + messageId.bare),
			MTPVector<MTPDocument>(), MTPPhoto(), MTPint(), MTPint());
	}();
	const auto flags
		= MTPDmessage::Flag::f_from_id
		  | (withMedia ? MTPDmessage::Flag::f_media : MTPDmessage::Flag());
	return MTP_message(
		MTP_flags(flags), MTP_int(messageId.bare),
		peerToMTP(peerFromUser(senderId)), MTPint(), MTPstring(),
		peerToMTP(peerId), MTPPeer(), MTPMessageFwdHeader(), MTP_long(0),
		MTPlong(), MTPPeer(), MTPMessageReplyHeader(), MTP_int(date),
		MTP_string(u"desktop scale check"_q), media, MTPReplyMarkup(),
		MTP_vector<MTPMessageEntity>(), MTP_int(0), MTP_int(0),
		MTPMessageReplies(), MTP_int(0), MTPstring(), MTPlong(),
		MTPMessageReactions(), MTPVector<MTPRestrictionReason>(), MTP_int(0),
		MTPint(), MTPlong(), MTPFactCheck(), MTPint(), MTPlong(),
		MTPSuggestedPost(), MTPint(), MTPstring(), MTPRichMessage());
}

[[nodiscard]] MTPmessages_Messages
DesktopScaleMessagesReply(QVector<MTPMessage> messages, int totalCount,
						  bool channel, int pts = 1) {
	const auto messageVector = MTP_vector<MTPMessage>(std::move(messages));
	const auto topics = MTP_vector<MTPForumTopic>(0);
	const auto chats = MTP_vector<MTPChat>(0);
	const auto users = MTP_vector<MTPUser>(0);
	if (channel) {
		return MTP_messages_channelMessages(
			MTP_flags(0), MTP_int(pts), MTP_int(totalCount), MTPint(),
			messageVector, topics, chats, users);
	}
	return MTP_messages_messagesSlice(MTP_flags(0), MTP_int(totalCount),
									  MTPint(), MTPint(), MTPSearchPostsFlood(),
									  messageVector, topics, chats, users);
}

[[nodiscard]] MTPChat DesktopScaleGroup(ChannelId id) {
	using Flag = MTPDchannel::Flag;
	return MTP_channel(
		MTP_flags(Flag::f_megagroup | Flag::f_access_hash), MTP_long(id.bare),
		MTP_long(id.bare + 100), MTP_string(u"Scale history group"_q),
		MTPstring(), MTP_chatPhotoEmpty(), MTP_int(1),
		MTPVector<MTPRestrictionReason>(), MTPChatAdminRights(),
		MTPChatBannedRights(), MTPChatBannedRights(), MTPint(),
		MTPVector<MTPUsername>(), MTPRecentStory(), MTPPeerColor(),
		MTPPeerColor(), MTPEmojiStatus(), MTPint(), MTPint(), MTPlong(),
		MTPlong(), MTPlong(), MTPlong());
}

[[nodiscard]] bool SeedDesktopScaleDialogs(Data::Session &data, UserId firstId,
										   int count) {
	auto users = DesktopScaleUsers(firstId, count, false);
	auto dialogs = DesktopScaleDialogs(firstId, count);
	auto messages = DesktopScaleMessages(firstId, count);
	data.processUsers(MTP_vector<MTPUser>(std::move(users)));
	data.applyDialogs(nullptr, messages, dialogs, count);
	return data.chatsList()->indexed()->size() == count;
}

template <typename Action>
[[nodiscard]] bool
WithDesktopScaleAccount(Main::Domain &domain, UserId selfId, Action action,
						Main::Account *reuseAccount = nullptr) {
	if (reuseAccount) {
		return action(not_null<Main::Account *>(reuseAccount));
	}
	const auto account = domain.add(MTP::Environment::Production);
	// Activating the synthetic account schedules removal of the startup
	// account, which has no session. Keep the synthetic account as its own
	// fallback and never hold a pointer to the startup one. The standalone
	// run exits after reporting, so the session is retained to avoid forced
	// logout's global media-mixer teardown in its headless Linux scenarios.
	auto cleanup = RegressionAccountCleanup(domain, account, account, true);
	account->mtp().stopForServerEnrollment();
	account->setSessionUserId(selfId);
	if (!account->createSession(RegressionUser(selfId, true, QString()),
								std::make_unique<Main::SessionSettings>())) {
		std::fprintf(stderr, "Desktop scale check failed: could not create a "
							 "synthetic session.\n");
		return false;
	}
	if (!WaitForRegressionCondition(
			[&] {
				return account->session().data().cacheIfAllowed() != nullptr;
			},
			15'000)) {
		std::fprintf(
			stderr,
			"Desktop scale check failed: the synthetic cache did not open.\n");
		return false;
	}
	// Let the deferred account bookkeeping queued by the activation run
	// before the measured step, so it is not counted against that step.
	auto settle = QEventLoop();
	QTimer::singleShot(150, &settle, &QEventLoop::quit);
	settle.exec();
	const auto passed = action(account);
	const auto cleaned = cleanup.cleanup();
	const auto sessionRetained = cleanup.retainedSession();
	const auto fallbackActive = cleanup.fallbackActive();
	const auto retained = sessionRetained && fallbackActive;
	if (!passed || !cleaned || !retained) {
		std::fprintf(stderr,
					 "Desktop scale check failed: scenario %s, cleanup %s, "
					 "session %s, fallback %s.\n",
					 passed ? "passed" : "failed", cleaned ? "ok" : "failed",
					 sessionRetained ? "retained" : "lost",
					 fallbackActive ? "active" : "inactive");
	}
	return cleaned && passed && retained;
}

auto gDesktopScaleWindowShown = false;

template <typename Function>
[[nodiscard]] bool WithDesktopScaleWindow(not_null<Main::Account *> account,
										  Function function) {
	auto &app = Core::App();
	auto window = app.activePrimaryWindow();
	if (!window) {
		auto anyWindow = false;
		for (const auto widget : QApplication::topLevelWidgets()) {
			if (const auto candidate = app.findWindow(widget)) {
				anyWindow = true;
				if (candidate->isPrimary()) {
					window = candidate;
					break;
				}
			}
		}
		if (!anyWindow) {
			app.createPrimaryWindowForLifecycleRegression();
			window = app.activePrimaryWindow();
		}
	}
	if (!window) {
		std::fprintf(stderr, "Desktop scale check failed: no primary "
							 "window.\n");
		return false;
	}
	if (window->maybeSession() != &account->session()) {
		app.windowActivated(window);
		window->showAccount(account);
		QCoreApplication::processEvents();
	}
	if (window->maybeSession() != &account->session()
		|| !window->sessionController()) {
		std::fprintf(stderr, "Desktop scale check failed: the primary window "
							 "does not show the synthetic account.\n");
		return false;
	}
	if (!std::exchange(gDesktopScaleWindowShown, true)) {
		window->firstShow();
		window->finishFirstShow();
	}
	window->widget()->hide();
	return function(
		not_null<Window::SessionController *>(window->sessionController()));
}

[[nodiscard]] int
DesktopScaleHistoryBlockItemCount(not_null<History *> history) {
	auto result = 0;
	for (const auto &block : history->blocks) {
		result += int(block->messages.size());
	}
	return result;
}

[[nodiscard]] bool DesktopScaleHistoryBlockItemCountMatches(
	not_null<History *> history, int expectedCount, const char *scenario) {
	const auto actualCount = DesktopScaleHistoryBlockItemCount(history);
	if (actualCount != expectedCount) {
		std::fprintf(stderr,
					 "Desktop scale check failed: %s expected %d history "
					 "items, found %d.\n",
					 scenario, expectedCount, actualCount);
	}
	return actualCount == expectedCount;
}

[[nodiscard]] HistoryWidget *
DesktopScaleShowHistory(not_null<Window::SessionController *> controller,
						not_null<History *> history, MsgId showAtMsgId) {
	controller->showPeerHistory(
		history,
		Window::SectionShow(Window::SectionShow::Way::ClearStack,
							anim::type::instant, anim::activation::background),
		showAtMsgId);
	QCoreApplication::processEvents();
	const auto widget = controller->content()->historyWidgetForRegressionTest();
	if (!widget || (widget->history() != history.get())) {
		std::fprintf(stderr,
					 "Desktop scale check failed: history widget was not "
					 "created for %s.\n",
					 history->peer->name().toUtf8().constData());
		return nullptr;
	}
	widget->hide();
	return widget;
}

[[nodiscard]] bool SeedDesktopScaleHistory(not_null<History *> history,
										   MsgId firstMessageId,
										   int loadedCount, UserId senderId,
										   bool withMedia, int dateBase = 0,
										   MsgId dateOrigin = 0) {
	history->getReadyFor(ShowAtTheEndMsgId);
	for (auto loaded = 0; loaded != loadedCount;) {
		const auto pageCount
			= std::min(kDesktopScalePageSize, loadedCount - loaded);
		const auto highId = firstMessageId.bare + loadedCount - loaded - 1;
		const auto lowId = highId - pageCount + 1;
		auto messages = QVector<MTPMessage>();
		messages.reserve(pageCount);
		for (auto id = highId; id >= lowId; --id) {
			const auto date
				= dateBase ? dateBase + int(id - dateOrigin.bare) : int(id);
			messages.push_back(DesktopScaleTimelineMessage(
				history->peer->id, senderId, MsgId(id), date, withMedia));
		}
		history->addOlderSlice(messages);
		loaded += pageCount;
	}
	return DesktopScaleHistoryBlockItemCountMatches(history, loadedCount,
													"history seed");
}

[[nodiscard]] bool DesktopScaleColdChatOpenWithinAbsoluteBudget(
	const DesktopScaleActionSample &sample) {
	return sample.passed && sample.nanoseconds && (*sample.nanoseconds > 0)
		   && (*sample.nanoseconds <= 50'000'000)
		   && sample.mainThreadStepsOverBudget
		   && (*sample.mainThreadStepsOverBudget == 0);
}

[[nodiscard]] DesktopScaleActionSample RunDesktopScaleColdChatOpen(
	not_null<Main::Account *> account,
	not_null<Window::SessionController *> windowController, UserId peerId,
	int loadedCount) {
	auto sample = DesktopScaleActionSample();
	auto &session = account->session();
	auto &data = session.data();
	data.processUsers(MTP_vector<MTPUser>({
		DesktopScaleUser(peerId, u"Scale cold chat peer"_q, false),
	}));
	const auto history = data.history(peerFromUser(peerId));
	if (&windowController->session() != &session
		|| !SeedDesktopScaleHistory(history, MsgId(10'000'000), loadedCount,
									peerId, false)) {
		std::fprintf(stderr,
					 "Desktop scale check failed: cold chat history could not "
					 "be prepared.\n");
		return sample;
	}
	sample = MeasureDesktopScaleAction([&] {
		return DesktopScaleShowHistory(windowController, history,
									   ShowAtTheEndMsgId)
			   != nullptr;
	});
	sample.passed = DesktopScaleColdChatOpenWithinAbsoluteBudget(sample);
	return sample;
}

[[nodiscard]] DesktopScaleActionSample RunDesktopScaleHistoryPage(
	Main::Domain &domain, int alreadyLoaded, UserId selfId, UserId peerId,
	Main::Account *reuseAccount = nullptr,
	Window::SessionController *windowController = nullptr) {
	constexpr auto kHistoryCount = 1'000'000;
	auto sample = DesktopScaleActionSample();
	const auto created = WithDesktopScaleAccount(
		domain, selfId,
		[&](auto account) {
			auto &session = account->session();
			auto &data = session.data();
			data.processUsers(MTP_vector<MTPUser>({
				DesktopScaleUser(peerId, u"Scale history peer"_q, false),
			}));
			const auto history = data.history(peerFromUser(peerId));
			if (!windowController
				|| (&windowController->session() != &session)) {
				std::fprintf(stderr, "Desktop scale check failed: history "
									 "window is unavailable.\n");
				return false;
			}
			const auto firstLoadedId = MsgId(kHistoryCount - alreadyLoaded + 1);
			if (!SeedDesktopScaleHistory(history, firstLoadedId, alreadyLoaded,
										 peerId, false)) {
				return false;
			}
			const auto historyWidget = DesktopScaleShowHistory(
				not_null<Window::SessionController *>(windowController),
				history, ShowAtTheEndMsgId);
			if (!historyWidget) {
				return false;
			}

			auto capture = ChannelSaveRequestCapture{
				.instance = &account->mtp(),
				.desktopScaleDataQueriesOnly = true,
			};
			const auto restoreCapture
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			historyWidget->loadMessages();
			const auto firstPageId = firstLoadedId.bare - kDesktopScalePageSize;
			auto messages = QVector<MTPMessage>();
			messages.reserve(kDesktopScalePageSize);
			for (auto id = firstLoadedId.bare - 1; id >= firstPageId; --id) {
				messages.push_back(DesktopScaleTimelineMessage(
					peerFromUser(peerId), peerId, MsgId(id), int(id)));
			}
			const auto reply = DesktopScaleMessagesReply(std::move(messages),
														 kHistoryCount, false);
			sample = ApplyDesktopScaleResponse<MTPmessages_GetHistory>(
				capture, mtpc_messages_getHistory, reply, [] { return true; });
			auto pageApplied = true;
			int64 firstMissingPageId = 0;
			for (auto id = firstPageId; id != firstLoadedId.bare; ++id) {
				const auto item = data.message(peerFromUser(peerId), MsgId(id));
				if (!item || !item->mainView()) {
					pageApplied = false;
					firstMissingPageId = id;
					break;
				}
			}
			if (!pageApplied) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: history page did not apply "
					"message %lld.\n",
					static_cast<long long>(firstMissingPageId));
			}
			const auto historyCountMatches
				= DesktopScaleHistoryBlockItemCountMatches(
					history, alreadyLoaded + kDesktopScalePageSize,
					"history page");
			sample.passed = sample.passed && pageApplied && historyCountMatches;
			return sample.passed;
		},
		reuseAccount);
	if (!created) {
		sample.passed = false;
	}
	return sample;
}

[[nodiscard]] DesktopScaleActionSample RunDesktopScaleDateHistoryPage(
	Main::Domain &domain, int alreadyLoaded, UserId selfId, UserId peerId,
	Main::Account *reuseAccount = nullptr,
	Window::SessionController *windowController = nullptr) {
	constexpr auto kHistoryCount = 1'000'000;
	constexpr auto kDateOffset = int64(500'000);
	const auto targetId = MsgId(kDateOffset);
	const auto targetDate = QDate(2020, 1, 1);
	const auto dateBase = int(targetDate.startOfDay().toSecsSinceEpoch());
	auto sample = DesktopScaleActionSample();
	const auto created = WithDesktopScaleAccount(
		domain, selfId,
		[&](auto account) {
			auto &session = account->session();
			auto &data = session.data();
			data.processUsers(MTP_vector<MTPUser>({
				DesktopScaleUser(peerId, u"Scale date peer"_q, false),
			}));
			const auto history = data.history(peerFromUser(peerId));
			if (!windowController
				|| (&windowController->session() != &session)) {
				std::fprintf(stderr, "Desktop scale check failed: date "
									 "window is unavailable.\n");
				return false;
			}
			if (!SeedDesktopScaleHistory(history, MsgId(kDateOffset + 100),
										 alreadyLoaded, peerId, false, dateBase,
										 targetId)) {
				return false;
			}
			const auto historyWidget = DesktopScaleShowHistory(
				not_null<Window::SessionController *>(windowController),
				history, ShowAtTheEndMsgId);
			if (!historyWidget) {
				return false;
			}

			auto capture = ChannelSaveRequestCapture{
				.instance = &account->mtp(),
				.desktopScaleDataQueriesOnly = true,
			};
			const auto restoreCapture
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			PeerData *resolvedPeer = nullptr;
			auto resolvedId = MsgId();
			session.api().resolveJumpToDate(
				Dialogs::Key(history), targetDate,
				[&](not_null<PeerData *> peer, MsgId id) {
					resolvedPeer = peer;
					resolvedId = id;
				});
			const auto targetMessage = DesktopScaleTimelineMessage(
				peerFromUser(peerId), peerId, targetId, dateBase + 1);
			const auto resolvedReply = MTP_messages_messages(
				MTP_vector<MTPMessage>({targetMessage}),
				MTP_vector<MTPForumTopic>(0), MTP_vector<MTPChat>(0),
				MTP_vector<MTPUser>(0));
			const auto resolvedSample
				= ApplyDesktopScaleResponse<MTPmessages_GetHistory>(
					capture, mtpc_messages_getHistory, resolvedReply,
					[] { return true; });
			if ((resolvedPeer != history->peer.get())
				|| (resolvedId != targetId)) {
				std::fprintf(stderr, "Desktop scale check failed: jump-to-date "
									 "did not resolve its target message.\n");
				return false;
			}
			if (!DesktopScaleHistoryBlockItemCountMatches(
					history, alreadyLoaded, "jump-to-date seed")) {
				return false;
			}

			const auto aroundSample = MeasureDesktopScaleAction([&] {
				const auto aroundWidget = DesktopScaleShowHistory(
					not_null<Window::SessionController *>(windowController),
					history, targetId);
				return aroundWidget == historyWidget;
			});
			if (!aroundSample.passed) {
				return false;
			}
			const auto firstPageId = kDateOffset - kDesktopScalePageSize / 2;
			const auto lastPageId = firstPageId + kDesktopScalePageSize;
			auto messages = QVector<MTPMessage>();
			messages.reserve(kDesktopScalePageSize);
			for (auto id = lastPageId - 1; id >= firstPageId; --id) {
				messages.push_back(DesktopScaleTimelineMessage(
					peerFromUser(peerId), peerId, MsgId(id),
					dateBase + int(id - kDateOffset)));
			}
			const auto reply = DesktopScaleMessagesReply(std::move(messages),
														 kHistoryCount, false);
			sample = ApplyDesktopScaleResponse<MTPmessages_GetHistory>(
				capture, mtpc_messages_getHistory, reply, [] { return true; });
			auto pageApplied = true;
			int64 firstMissingPageId = 0;
			for (auto id = firstPageId; id != lastPageId; ++id) {
				const auto item = data.message(peerFromUser(peerId), MsgId(id));
				if (!item || !item->mainView()) {
					pageApplied = false;
					firstMissingPageId = id;
					break;
				}
			}
			if (!pageApplied) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: jump-to-date page did not "
					"apply message %lld.\n",
					static_cast<long long>(firstMissingPageId));
			}
			const auto historyCountMatches
				= DesktopScaleHistoryBlockItemCountMatches(
					history, kDesktopScalePageSize, "jump-to-date page");
			sample.nanoseconds
				= resolvedSample.nanoseconds && aroundSample.nanoseconds
						  && sample.nanoseconds
					  ? std::optional<qint64>(*resolvedSample.nanoseconds
											  + *aroundSample.nanoseconds
											  + *sample.nanoseconds)
					  : std::nullopt;
			sample.mainThreadStepsOverBudget = SumDesktopScaleStalls({
				resolvedSample.mainThreadStepsOverBudget,
				aroundSample.mainThreadStepsOverBudget,
				sample.mainThreadStepsOverBudget,
			});
			sample.passed = resolvedSample.passed && aroundSample.passed
							&& sample.passed && pageApplied
							&& historyCountMatches;
			return sample.passed;
		},
		reuseAccount);
	if (!created) {
		sample.passed = false;
	}
	return sample;
}

struct DesktopScaleSearchUpdateSamples final {
	DesktopScaleActionSample search;
	DesktopScaleActionSample updateBurst;
};

[[nodiscard]] QVector<MTPMessage> DesktopScaleSearchMessages(UserId firstId,
															 int dialogCount) {
	auto messages = QVector<MTPMessage>();
	messages.reserve(kDesktopScalePageSize);
	for (auto i = 0; i != kDesktopScalePageSize; ++i) {
		const auto userId = UserId(firstId.bare + (i % dialogCount));
		const auto messageId = MsgId(1'000'000 + i / dialogCount);
		messages.push_back(
			DesktopScaleTimelineMessage(peerFromUser(userId), userId, messageId,
										int(base::unixtime::now())));
	}
	return messages;
}

[[nodiscard]] QVector<MTPMessage>
DesktopScaleUpdateBurstMessages(UserId firstId, int dialogCount, int firstDate,
								int updateCount = kDesktopScaleUpdateCount) {
	auto messages = QVector<MTPMessage>();
	messages.reserve(updateCount);
	for (auto i = 0; i != updateCount; ++i) {
		const auto userId = UserId(firstId.bare + (i % dialogCount));
		messages.push_back(DesktopScaleTimelineMessage(
			peerFromUser(userId), userId,
			MsgId(kDesktopScaleUpdateMessageBase + i), firstDate + i));
	}
	return messages;
}

[[nodiscard]] DesktopScaleSearchUpdateSamples
RunDesktopScaleSearchAndUpdates(Main::Domain &domain, int dialogCount,
								UserId selfId, UserId firstId,
								Main::Account *reuseAccount = nullptr) {
	constexpr auto kSearchResultCount = kDesktopScalePageSize;
	auto samples = DesktopScaleSearchUpdateSamples();
	const auto created = WithDesktopScaleAccount(
		domain, selfId,
		[&](auto account) {
			auto &session = account->session();
			auto &data = session.data();
			if (!SeedDesktopScaleDialogs(data, firstId, dialogCount)) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: expected %d loaded dialogs.\n",
					dialogCount);
				return false;
			}

			auto capture = ChannelSaveRequestCapture{
				.instance = &account->mtp(),
				.desktopScaleDataQueriesOnly = true,
			};
			const auto restoreCapture
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			auto searchResult = std::optional<Api::GlobalMediaResult>();
			const auto offsetPeer = peerFromUser(firstId);
			session.api().requestGlobalMedia(
				Storage::SharedMediaType::kCount, u"desktop scale check"_q, 0,
				Data::MessagePosition{
					.fullId = FullMsgId(offsetPeer, MsgId(1)),
				},
				[&](Api::GlobalMediaResult result) {
					searchResult = std::move(result);
				});
			const auto searchReply = DesktopScaleMessagesReply(
				DesktopScaleSearchMessages(firstId, dialogCount),
				kSearchResultCount, false);
			samples.search
				= ApplyDesktopScaleResponse<MTPmessages_SearchGlobal>(
					capture, mtpc_messages_searchGlobal, searchReply,
					[] { return true; });
			const auto searchResultAvailable = bool(searchResult);
			if (!searchResultAvailable) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: search result callback "
					"returned no result.\n");
			}
			const auto hitCountMatches
				= searchResultAvailable
				  && (searchResult->messageIds.size() == kSearchResultCount);
			if (searchResultAvailable && !hitCountMatches) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: global search expected %d "
					"hits, found %zu.\n",
					kSearchResultCount, searchResult->messageIds.size());
			}
			auto missingSearchHit = std::optional<FullMsgId>();
			if (searchResultAvailable) {
				for (const auto &position : searchResult->messageIds) {
					if (!data.message(position.fullId)) {
						missingSearchHit = position.fullId;
						break;
					}
				}
			}
			if (missingSearchHit) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: global search hit for peer "
					"%lld message %lld was not applied.\n",
					static_cast<long long>(missingSearchHit->peer.value),
					static_cast<long long>(missingSearchHit->msg.bare));
			}
			const auto searchApplied
				= searchResultAvailable && hitCountMatches && !missingSearchHit;
			samples.search.passed = samples.search.passed && searchApplied;

			session.updates().completeInitialStateForRegressionTest(1);
			session.updates().getDifference();
			const auto firstDate
				= int(base::unixtime::now()) + kDesktopScaleUpdateCount + 10;
			auto updateMessages = DesktopScaleUpdateBurstMessages(
				firstId, dialogCount, firstDate);
			ranges::reverse(updateMessages);
			const auto beforeUpdateState
				= DesktopScaleChatListSnapshot(*data.chatsList());
			const auto interleavedPeer = peerFromUser(firstId);
			const auto interleavedMessageId
				= MsgId(kDesktopScaleInterleavedMessageId);
			const auto interleavedUpdate = MTP_updateNewMessage(
				DesktopScaleTimelineMessage(
					interleavedPeer, firstId, interleavedMessageId,
					firstDate + kDesktopScaleUpdateCount),
				MTP_int(2 + kDesktopScaleUpdateCount), MTP_int(1));
			const auto interleavedUpdates = MTP_updates(
				MTP_vector<MTPUpdate>({interleavedUpdate}),
				MTP_vector<MTPUser>(0), MTP_vector<MTPChat>(0),
				MTP_int(firstDate + kDesktopScaleUpdateCount), MTP_int(0));
			const auto difference = MTP_updates_difference(
				MTP_vector<MTPMessage>(std::move(updateMessages)),
				MTP_vector<MTPEncryptedMessage>(0), MTP_vector<MTPUpdate>(0),
				MTP_vector<MTPChat>(0), MTP_vector<MTPUser>(0),
				MTP_updates_state(MTP_int(1 + kDesktopScaleUpdateCount),
								  MTP_int(0),
								  MTP_int(int(base::unixtime::now())),
								  MTP_int(0), MTP_int(0)));
			auto burstMessagesAdded = std::vector<std::pair<PeerId, MsgId>>();
			auto interleavedSent = false;
			auto interleavedDeferred = false;
			auto interleavedAppliedAfterBurst = false;
			auto interleavedPtsAtSend = 0;
			auto reconnectRequestedDuringDifference = false;
			auto reconnectDeferredUntilCommit = false;
			auto reconnectRefetchAfterDifference = false;
			auto differenceApplied = false;
			auto differenceLoop = QEventLoop();
			auto messageLifetime = rpl::lifetime();
			const auto capturedDifferenceRequests = [&] {
				return std::count_if(
					capture.requests.begin(), capture.requests.end(),
					[](const auto &request) {
						return !request.body.isEmpty()
							   && (static_cast<uint32>(request.body.front())
								   == mtpc_updates_getDifference);
					});
			};
			data.newItemAdded()
				| rpl::on_next(
					[&](not_null<HistoryItem *> item) {
						const auto id = item->id;
						if ((id.bare >= kDesktopScaleUpdateMessageBase)
							&& (id.bare < kDesktopScaleUpdateMessageBase
											  + kDesktopScaleUpdateCount)) {
							burstMessagesAdded.emplace_back(
								item->history()->peer->id, id);
							if (!interleavedSent
								&& (id.bare
									== kDesktopScaleUpdateMessageBase)) {
								interleavedSent = true;
								interleavedPtsAtSend = session.updates().pts();
								session.updates()
									.receiveUpdatesForRegressionTest(
										interleavedUpdates);
								interleavedDeferred
									= !data.message(interleavedPeer,
													interleavedMessageId)
									  && (burstMessagesAdded.size() == 1)
									  && (interleavedPtsAtSend == 1);
								session.updates().getDifferenceAfterReconnect();
								reconnectRequestedDuringDifference = true;
								reconnectDeferredUntilCommit
									= (capturedDifferenceRequests() == 0);
							}
						} else if (id == interleavedMessageId) {
							interleavedAppliedAfterBurst
								= (burstMessagesAdded.size()
								   == kDesktopScaleUpdateCount)
								  && (session.updates().pts()
									  == 2 + kDesktopScaleUpdateCount);
							differenceApplied = true;
							differenceLoop.quit();
						}
					},
					messageLifetime);
			samples.updateBurst = ApplyDesktopScaleResponse<
				MTPupdates_GetDifference>(
				capture, mtpc_updates_getDifference, difference, [&] {
					if (!differenceApplied) {
						QTimer::singleShot(5'000, &differenceLoop,
										   &QEventLoop::quit);
						differenceLoop.exec();
						reconnectRefetchAfterDifference
							= reconnectDeferredUntilCommit
							  && (capturedDifferenceRequests() == 1);
					}
					if (!interleavedDeferred || !interleavedAppliedAfterBurst
						|| !reconnectRequestedDuringDifference
						|| !reconnectRefetchAfterDifference) {
						std::fprintf(
							stderr,
							"Desktop scale check failed: updates.getDifference "
							"did not defer updates or reconnect recovery to "
							"the burst "
							"end.\n");
						return false;
					}
					if (burstMessagesAdded.size() != kDesktopScaleUpdateCount) {
						std::fprintf(
							stderr,
							"Desktop scale check failed: updates.getDifference "
							"added %zu burst messages, expected %d.\n",
							burstMessagesAdded.size(),
							kDesktopScaleUpdateCount);
						return false;
					}
					for (auto i = 0; i != kDesktopScaleUpdateCount; ++i) {
						const auto userId
							= UserId(firstId.bare + (i % dialogCount));
						const auto expectedPeer = peerFromUser(userId);
						const auto expectedId
							= MsgId(kDesktopScaleUpdateMessageBase + i);
						if ((burstMessagesAdded[i].first != expectedPeer)
							|| (burstMessagesAdded[i].second != expectedId)) {
							std::fprintf(
								stderr,
								"Desktop scale check failed: "
								"updates.getDifference "
								"message order mismatch at index %d.\n",
								i);
							return false;
						}
						if (!data.message(expectedPeer, expectedId)) {
							std::fprintf(
								stderr,
								"Desktop scale check failed: "
								"updates.getDifference "
								"did not retain message %lld in its chat.\n",
								static_cast<long long>(expectedId.bare));
							return false;
						}
					}
					if ((burstMessagesAdded.back().second
						 != MsgId(kDesktopScaleUpdateMessageBase
								  + kDesktopScaleUpdateCount - 1))) {
						return false;
					}
					if (!data.message(interleavedPeer, interleavedMessageId)) {
						return false;
					}
					return true;
				});
			auto updatesApplied = true;
			for (auto i = 0; i != kDesktopScaleUpdateCount; ++i) {
				const auto userId = UserId(firstId.bare + (i % dialogCount));
				const auto messageId
					= MsgId(kDesktopScaleUpdateMessageBase + i);
				if (!data.message(peerFromUser(userId), messageId)) {
					std::fprintf(
						stderr,
						"Desktop scale check failed: updates.getDifference "
						"did not apply message %lld.\n",
						static_cast<long long>(messageId.bare));
					updatesApplied = false;
					break;
				}
			}
			samples.updateBurst.passed
				= samples.updateBurst.passed && updatesApplied
				  && DesktopScaleUpdateBurstStateMatches(beforeUpdateState,
														 *data.chatsList(),
														 firstId, dialogCount);
			if (reconnectRefetchAfterDifference) {
				const auto emptyRefetch = MTP_updates_differenceEmpty(
					MTP_int(firstDate + kDesktopScaleUpdateCount + 10),
					MTP_int(0));
				const auto refetchCompleted
					= ApplyDesktopScaleResponse<MTPupdates_GetDifference>(
						capture, mtpc_updates_getDifference, emptyRefetch,
						[] { return true; });
				samples.updateBurst.passed
					= samples.updateBurst.passed && refetchCompleted.passed;
			}
			auto baselineStateMatches = true;
			if (dialogCount == 50) {
				constexpr auto kBaselineDialogCount = 3;
				constexpr auto kBaselineUpdateCount = 32;
				const auto baselineFirstId = UserId(firstId.bare + 100'000);
				auto existingRows = std::vector<Dialogs::Key>();
				for (const auto &row : data.chatsList()->indexed()->all()) {
					existingRows.push_back(row->key());
				}
				for (const auto &key : existingRows) {
					data.removeChatListEntry(key);
				}
				if (!SeedDesktopScaleDialogs(data, baselineFirstId,
											 kBaselineDialogCount)) {
					baselineStateMatches = false;
				} else {
					const auto beforeBaseline
						= DesktopScaleChatListSnapshot(*data.chatsList());
					const auto baselineDate = int(base::unixtime::now())
											  + kBaselineUpdateCount + 10;
					const auto baselineMessages
						= DesktopScaleUpdateBurstMessages(
							baselineFirstId, kBaselineDialogCount, baselineDate,
							kBaselineUpdateCount);
					// The pre-batching difference path passed this ascending
					// wire vector directly to processMessages. Check that the
					// state model used above reproduces that baseline behavior.
					data.processMessages(baselineMessages,
										 NewMessageType::Unread);
					baselineStateMatches = DesktopScaleUpdateBurstStateMatches(
						beforeBaseline, *data.chatsList(), baselineFirstId,
						kBaselineDialogCount, kBaselineUpdateCount, false);
				}
				if (!baselineStateMatches) {
					std::fprintf(
						stderr,
						"Desktop scale check failed: the expected-state model "
						"did not match base processMessages behavior.\n");
				}
			}
			return samples.search.passed && samples.updateBurst.passed
				   && baselineStateMatches;
		},
		reuseAccount);
	if (!created) {
		samples.search.passed = false;
		samples.updateBurst.passed = false;
	}
	return samples;
}

[[nodiscard]] DesktopScaleActionSample
RunDesktopScaleDialogs(Main::Domain &domain, int alreadyLoaded, UserId firstId,
					   Main::Account *reuseAccount = nullptr) {
	auto sample = DesktopScaleActionSample();
	const auto created = WithDesktopScaleAccount(
		domain, UserId(firstId.bare - 1),
		[&](auto account) {
			auto &session = account->session();
			auto &data = session.data();
			if (!SeedDesktopScaleDialogs(data, firstId, alreadyLoaded)) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: preloaded dialog count did "
					"not match %d.\n",
					alreadyLoaded);
				return false;
			}

			auto capture = ChannelSaveRequestCapture{
				.instance = &account->mtp(),
			};
			const auto restoreCapture
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			session.api().requestDialogs(nullptr);
			const auto pageStart = UserId(firstId.bare + alreadyLoaded);
			auto pageUsers
				= DesktopScaleUsers(pageStart, kDesktopScalePageSize, false);
			auto pageDialogs
				= DesktopScaleDialogs(pageStart, kDesktopScalePageSize);
			auto pageMessages
				= DesktopScaleMessages(pageStart, kDesktopScalePageSize);
			const auto reply = MTP_messages_dialogs(
				MTP_vector<MTPDialog>(std::move(pageDialogs)),
				MTP_vector<MTPMessage>(std::move(pageMessages)),
				MTP_vector<MTPChat>(0),
				MTP_vector<MTPUser>(std::move(pageUsers)));
			sample = ApplyDesktopScaleResponse<MTPmessages_GetDialogs>(
				capture, mtpc_messages_getDialogs, reply, [&] {
					return data.chatsList()->indexed()->size()
						   == alreadyLoaded + kDesktopScalePageSize;
				});
			if (!sample.passed) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: applying the dialogs page "
					"did not produce the expected list.\n");
			}
			return sample.passed;
		},
		reuseAccount);
	if (!created) {
		sample.passed = false;
	}
	return sample;
}

[[nodiscard]] bool
RunDesktopScaleDialogStateRegression(Main::Domain &domain,
									 Main::Account *reuseAccount = nullptr) {
	const auto viewportMoves = std::vector<Dialogs::PositionChange>{
		{.from = 400, .to = 300, .height = 50},
		{.from = 800, .to = 350, .height = 50},
	};
	const auto actualScrollTop
		= Dialogs::scrollTopAfterMoves(325, viewportMoves);
	if (actualScrollTop != 425) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=main "
					 "property=scroll-top expected=425 actual=%d.\n",
					 actualScrollTop);
		return false;
	}
	const auto downwardMove = std::vector<Dialogs::PositionChange>{
		{.from = 100, .to = 300, .height = 50},
	};
	const auto downwardScrollTop
		= Dialogs::scrollTopAfterMoves(325, downwardMove);
	if (downwardScrollTop != 275) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=main "
					 "property=scroll-top expected=275 actual=%d.\n",
					 downwardScrollTop);
		return false;
	}
	const auto movedAnchor = std::vector<Dialogs::PositionChange>{
		{.from = 300, .to = 500, .height = 50},
	};
	const auto movedAnchorScrollTop
		= Dialogs::scrollTopAfterMoves(325, movedAnchor);
	if (movedAnchorScrollTop != 325) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=main "
					 "property=scroll-anchor expected=325 actual=%d.\n",
					 movedAnchorScrollTop);
		return false;
	}
	const auto singleVisibleMove = std::vector<Dialogs::PositionChange>{
		{.from = 500, .to = 0, .height = 50},
	};
	const auto singleVisibleMoveScrollTop
		= Dialogs::scrollTopAfterMoves(510, singleVisibleMove);
	if (singleVisibleMoveScrollTop != 560) {
		std::fprintf(stderr,
					 "Desktop scale state mismatch: list=main "
					 "property=scroll-top expected=560 actual=%d.\n",
					 singleVisibleMoveScrollTop);
		return false;
	}
	constexpr auto kLoaded = 20;
	const auto firstId = UserId(6'000'000);
	const auto passed = WithDesktopScaleAccount(
		domain, UserId(firstId.bare - 1),
		[&](auto account) {
			auto &data = account->session().data();
			auto users = DesktopScaleUsers(firstId, kLoaded, false);
			const auto dialogs = DesktopScaleDialogs(firstId, kLoaded, true, 9);
			// Every loaded chat gets its own date, so list order never
			// depends on how equal dates are tied. Archived chats 1..9 are
			// the preview candidates and chat 9 is the oldest, so it starts
			// outside the first eight. Chat 10 is the newest unpinned chat
			// and chat 19 the oldest, below every page row.
			auto messages = DesktopScaleMessages(firstId, kLoaded);
			for (auto i = 0; i != kLoaded; ++i) {
				const auto date = (i == 0)			  ? 100
								  : (i == 3)		  ? 30
								  : (i < 9)			  ? (20 + i)
								  : (i == 9)		  ? 5
								  : (i < kLoaded - 1) ? (200 - i)
													  : 1;
				messages[i]
					= DesktopScaleMessage(UserId(firstId.bare + i), 1, date);
			}
			data.processUsers(MTP_vector<MTPUser>(std::move(users)));
			data.applyDialogs(nullptr, messages, dialogs, kLoaded);

			const auto archive = data.folderLoaded(Data::Folder::kId);
			if (!archive) {
				std::fprintf(stderr,
							 "Desktop scale check failed: the archive folder "
							 "was not created from the dialogs.\n");
				return false;
			}
			const auto newestArchiveUser = UserId(firstId.bare + 9);
			const auto newestArchiveHistory
				= data.historyLoaded(peerFromUser(newestArchiveUser));
			const auto archivePreviewContains = [&](const auto &lastHistories) {
				return newestArchiveHistory
					   && ranges::contains(lastHistories, newestArchiveHistory,
										   [](not_null<History *> history) {
											   return history.get();
										   });
			};
			if (!newestArchiveHistory
				|| archivePreviewContains(archive->lastHistories())) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: archive preview fixture did "
					"not "
					"place its candidate below the first eight chats.\n");
				return false;
			}
			const auto mainBefore
				= DesktopScaleChatListSnapshot(*data.chatsList());
			const auto archiveBefore
				= DesktopScaleChatListSnapshot(*archive->chatsList());

			const auto pageStart = UserId(firstId.bare + kLoaded);
			auto pageUsers = QVector<MTPUser>();
			pageUsers.reserve(kDesktopScalePageSize);
			for (auto i = 0; i != kDesktopScalePageSize; ++i) {
				pageUsers.push_back(DesktopScaleUser(
					UserId(pageStart.bare + i),
					u"Q Scale Peer %1"_q.arg(i, 5, 10, QChar('0')), false));
			}
			auto requestPageOrder = std::vector<PeerId>();
			requestPageOrder.reserve(kDesktopScalePageSize);
			for (auto i = 0; i != kDesktopScalePageSize; ++i) {
				requestPageOrder.push_back(
					peerFromUser(UserId(pageStart.bare + i)));
			}
			auto expectedPageOrder = requestPageOrder;
			std::reverse(begin(expectedPageOrder), end(expectedPageOrder));
			const auto pageDialogs
				= DesktopScaleDialogs(pageStart, kDesktopScalePageSize);
			const auto pageMessages
				= DesktopScaleMessages(pageStart, kDesktopScalePageSize);
			const auto mainIndexed = data.chatsList()->indexed();
			const auto archiveIndexed = archive->chatsList()->indexed();
			mainIndexed->freeze();
			archiveIndexed->freeze();
			data.processUsers(MTP_vector<MTPUser>(std::move(pageUsers)));
			data.applyDialogs(nullptr, pageMessages, pageDialogs,
							  kDesktopScalePageSize);

			const auto mainPendingPageOrder = DesktopScalePageOrder(
				data.chatsList()->indexed()->all(), requestPageOrder);
			const auto mainPendingOrderPreserved
				= (mainPendingPageOrder == requestPageOrder);
			if (!mainPendingOrderPreserved) {
				DesktopScalePrintPeerOrderMismatch("main-while-frozen",
												   requestPageOrder,
												   mainPendingPageOrder);
			}
			const auto letterList
				= data.chatsList()->indexed()->filtered(QChar('q'));
			const auto letterPendingPageOrder
				= letterList
					  ? DesktopScalePageOrder(*letterList, requestPageOrder)
					  : std::vector<PeerId>();
			const auto letterPendingOrderPreserved
				= (letterPendingPageOrder == requestPageOrder);
			if (!letterPendingOrderPreserved) {
				DesktopScalePrintPeerOrderMismatch("letter-Q-while-frozen",
												   requestPageOrder,
												   letterPendingPageOrder);
			}
			mainIndexed->unfreeze();
			archiveIndexed->unfreeze();
			const auto actualPageOrder = DesktopScalePageOrder(
				data.chatsList()->indexed()->all(), expectedPageOrder);
			const auto pageOrderMatches
				= (actualPageOrder == expectedPageOrder);
			if (!pageOrderMatches) {
				DesktopScalePrintPeerOrderMismatch(
					"main-after-unfreeze", expectedPageOrder, actualPageOrder);
			}
			const auto letterListAfter
				= data.chatsList()->indexed()->filtered(QChar('q'));
			const auto letterPageOrder
				= letterListAfter ? DesktopScalePageOrder(*letterListAfter,
														  expectedPageOrder)
								  : std::vector<PeerId>();
			const auto letterOrderMatches
				= (letterPageOrder == expectedPageOrder);
			if (!letterOrderMatches) {
				DesktopScalePrintPeerOrderMismatch("letter-Q-after-unfreeze",
												   expectedPageOrder,
												   letterPageOrder);
			}
			const auto loadedAfter
				= DesktopScaleHistoryCount(*data.chatsList())
				  + DesktopScaleHistoryCount(*archive->chatsList());
			if (loadedAfter != kLoaded + kDesktopScalePageSize) {
				std::fprintf(stderr,
							 "Desktop scale state mismatch: property=order "
							 "expected_dialogs=%d actual_dialogs=%d.\n",
							 kLoaded + kDesktopScalePageSize, loadedAfter);
			}
			const auto statePreserved
				= DesktopScaleChatListStatePreserved(
					  mainBefore, *data.chatsList(), true, "main")
				  && DesktopScaleChatListStatePreserved(
					  archiveBefore, *archive->chatsList(), false, "archive");
			if ((loadedAfter != kLoaded + kDesktopScalePageSize)
				|| !pageOrderMatches || !mainPendingOrderPreserved
				|| !letterPendingOrderPreserved || !letterOrderMatches
				|| !statePreserved) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: dialogs page changed "
					"order, pinned chats, folders, or unread counts.\n");
				return false;
			}

			const auto mainBeforeRedate
				= DesktopScaleChatListSnapshot(*data.chatsList());
			const auto archiveBeforeRedate
				= DesktopScaleChatListSnapshot(*archive->chatsList());
			const auto movingDownUser = UserId(firstId.bare + 10);
			const auto movingUpUser = UserId(firstId.bare + kLoaded - 1);
			const auto movingDownHistory
				= data.historyLoaded(peerFromUser(movingDownUser));
			const auto movingUpHistory
				= data.historyLoaded(peerFromUser(movingUpUser));
			if (!movingDownHistory || !movingUpHistory) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: move history is missing.\n");
				return false;
			}
			const auto movingDownRow
				= mainIndexed->getRow(Dialogs::Key(movingDownHistory));
			const auto movingUpRow
				= mainIndexed->getRow(Dialogs::Key(movingUpHistory));
			if (!movingDownRow || !movingUpRow) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: move rows are missing.\n");
				return false;
			}
			const auto movingDownBeforeTop = movingDownRow->top();
			const auto movingUpBeforeTop = movingUpRow->top();
			auto movementChanges
				= std::vector<std::pair<History *, Dialogs::PositionChange>>();
			auto movementBatches = std::vector<
				std::vector<std::pair<History *, Dialogs::PositionChange>>>();
			auto movementLifetime = rpl::lifetime();
			data.chatListEntryMoveBatches()
				| rpl::on_next(
					[&](const Data::Session::ChatListEntryMoveBatch &events) {
						auto batch = std::vector<
							std::pair<History *, Dialogs::PositionChange>>();
						for (const auto &event : events) {
							const auto history = event.key.history();
							if ((event.filterId == FilterId())
								&& ((history == movingDownHistory)
									|| (history == movingUpHistory))) {
								batch.emplace_back(history, event.moved);
							}
						}
						if (!batch.empty()) {
							movementBatches.push_back(std::move(batch));
						}
					},
					movementLifetime);
			data.chatListEntryRefreshes()
				| rpl::on_next(
					[&](const Data::Session::ChatListEntryRefresh &event) {
						const auto history = event.key.history();
						if ((event.filterId == FilterId())
							&& ((history == movingDownHistory)
								|| (history == movingUpHistory))) {
							movementChanges.emplace_back(history, event.moved);
						}
					},
					movementLifetime);
			const auto redatedMessages = QVector<MTPMessage>{
				DesktopScaleMessage(movingUpUser, 2, 40),
				DesktopScaleMessage(movingDownUser, 2, 5),
				DesktopScaleMessage(newestArchiveUser, 2, 150),
			};
			const auto redatedDialogs = QVector<MTPDialog>{
				DesktopScaleDialog(movingUpUser, false, 0, 0, 2),
				DesktopScaleDialog(movingDownUser, false, 0, 0, 2),
				DesktopScaleDialog(newestArchiveUser, false, 0,
								   Data::Folder::kId, 2),
			};
			data.applyDialogs(nullptr, redatedMessages, redatedDialogs, 3);

			auto expectedRedatedOrder = mainBeforeRedate.order;
			ranges::stable_sort(
				begin(expectedRedatedOrder), end(expectedRedatedOrder),
				[](const Dialogs::Key &a, const Dialogs::Key &b) {
					return a.entry()->sortKeyInChatList(FilterId())
						   > b.entry()->sortKeyInChatList(FilterId());
				});
			auto expectedArchiveOrder = archiveBeforeRedate.order;
			ranges::stable_sort(
				begin(expectedArchiveOrder), end(expectedArchiveOrder),
				[](const Dialogs::Key &a, const Dialogs::Key &b) {
					return a.entry()->sortKeyInChatList(FilterId())
						   > b.entry()->sortKeyInChatList(FilterId());
				});
			const auto archiveAfterRedate
				= DesktopScaleChatListSnapshot(*archive->chatsList());
			const auto archiveOrderMatches
				= (archiveAfterRedate.order == expectedArchiveOrder);
			if (!archiveOrderMatches) {
				DesktopScalePrintDialogOrderMismatch(
					"archive-after-redate", "order", expectedArchiveOrder,
					archiveAfterRedate.order);
			}
			const auto mainAfterRedate
				= DesktopScaleChatListSnapshot(*data.chatsList());
			const auto movingDownAfterTop = movingDownRow->top();
			const auto movingUpAfterTop = movingUpRow->top();
			const auto redatedOrderMatches
				= (mainAfterRedate.order == expectedRedatedOrder);
			if (!redatedOrderMatches) {
				DesktopScalePrintDialogOrderMismatch(
					"main-after-redate", "order", expectedRedatedOrder,
					mainAfterRedate.order);
			}
			const auto movementChangeExists = [&](History *history, int from,
												  int to) {
				return ranges::any_of(movementChanges, [&](const auto &change) {
					return (change.first == history)
						   && (change.second.from == from)
						   && (change.second.to == to);
				});
			};
			const auto movingDownEventExists = movementChangeExists(
				movingDownHistory, movingDownBeforeTop, movingDownAfterTop);
			const auto movingUpEventExists = movementChangeExists(
				movingUpHistory, movingUpBeforeTop, movingUpAfterTop);
			const auto movementBatchMatches
				= (movementBatches.size() == 1)
				  && (movementBatches.front().size() == 2)
				  && (movementBatches.front()[0].first
					  != movementBatches.front()[1].first)
				  && (movementBatches.front()[0].second.from
					  < movementBatches.front()[1].second.from)
				  && ranges::any_of(movementBatches.front(),
									[&](const auto &move) {
										return move.first == movingDownHistory;
									})
				  && ranges::any_of(movementBatches.front(),
									[&](const auto &move) {
										return move.first == movingUpHistory;
									});
			if (!movementBatchMatches) {
				std::fprintf(stderr,
							 "Desktop scale state mismatch: list=main "
							 "property=movement-batch expected=one ordered "
							 "two-row batch "
							 "actual=%zu batches.\n",
							 movementBatches.size());
			}
			const auto positionOf = [](const std::vector<Dialogs::Key> &order,
									   uint64 dialogId) {
				const auto i
					= ranges::find_if(order, [&](const Dialogs::Key &key) {
						  return DesktopScaleDialogId(key) == dialogId;
					  });
				return (i == end(order)) ? order.size()
										 : size_t(i - begin(order));
			};
			const auto movingDownBefore
				= positionOf(mainBeforeRedate.order, movingDownUser.bare);
			const auto movingDownAfter
				= positionOf(mainAfterRedate.order, movingDownUser.bare);
			const auto movingUpBefore
				= positionOf(mainBeforeRedate.order, movingUpUser.bare);
			const auto movingUpAfter
				= positionOf(mainAfterRedate.order, movingUpUser.bare);
			const auto movedDownPastSeveral
				= (movingDownAfter > movingDownBefore)
				  && (movingDownAfter - movingDownBefore >= 5);
			const auto movedUpPastSeveral
				= (movingUpAfter < movingUpBefore)
				  && (movingUpBefore - movingUpAfter >= 5);
			if (!movedDownPastSeveral) {
				std::fprintf(
					stderr,
					"Desktop scale state mismatch: list=main property=order "
					"dialog=%llu expected=move-down-by-5 "
					"actual=%llu-to-%llu.\n",
					static_cast<unsigned long long>(movingDownUser.bare),
					static_cast<unsigned long long>(movingDownBefore),
					static_cast<unsigned long long>(movingDownAfter));
			}
			if (!movedUpPastSeveral) {
				std::fprintf(
					stderr,
					"Desktop scale state mismatch: list=main property=order "
					"dialog=%llu expected=move-up-by-5 actual=%llu-to-%llu.\n",
					static_cast<unsigned long long>(movingUpUser.bare),
					static_cast<unsigned long long>(movingUpBefore),
					static_cast<unsigned long long>(movingUpAfter));
			}
			if (!movingDownEventExists
				|| !(movingDownBeforeTop < movingDownAfterTop)) {
				const auto actual
					= ranges::find_if(movementChanges, [&](const auto &change) {
						  return (change.first == movingDownHistory)
								 && (change.second.from != change.second.to);
					  });
				std::fprintf(
					stderr,
					"Desktop scale state mismatch: list=main "
					"property=movement dialog=%llu expected=%d-to-%d "
					"actual=%s%d-to-%d.\n",
					static_cast<unsigned long long>(movingDownUser.bare),
					movingDownBeforeTop, movingDownAfterTop,
					(actual == end(movementChanges)) ? "missing/" : "",
					(actual == end(movementChanges)) ? -1 : actual->second.from,
					(actual == end(movementChanges)) ? -1 : actual->second.to);
			}
			if (!movingUpEventExists
				|| !(movingUpBeforeTop > movingUpAfterTop)) {
				const auto actual
					= ranges::find_if(movementChanges, [&](const auto &change) {
						  return (change.first == movingUpHistory)
								 && (change.second.from != change.second.to);
					  });
				std::fprintf(
					stderr,
					"Desktop scale state mismatch: list=main "
					"property=movement dialog=%llu expected=%d-to-%d "
					"actual=%s%d-to-%d.\n",
					static_cast<unsigned long long>(movingUpUser.bare),
					movingUpBeforeTop, movingUpAfterTop,
					(actual == end(movementChanges)) ? "missing/" : "",
					(actual == end(movementChanges)) ? -1 : actual->second.from,
					(actual == end(movementChanges)) ? -1 : actual->second.to);
			}
			const auto archivePreviewAfter = archive->lastHistories();
			const auto newestArchivePreviewMatches
				= !archivePreviewAfter.empty()
				  && (archivePreviewAfter.front().get() == newestArchiveHistory)
				  && archivePreviewContains(archivePreviewAfter);
			if (!newestArchivePreviewMatches) {
				std::fprintf(
					stderr,
					"Desktop scale state mismatch: list=archive "
					"property=lastHistories dialog=%llu expected=first "
					"actual=%s.\n",
					static_cast<unsigned long long>(newestArchiveUser.bare),
					archivePreviewAfter.empty() ? "empty"
												: "different-dialog-first");
			}
			const auto loadedAfterRedate
				= DesktopScaleHistoryCount(*data.chatsList())
				  + DesktopScaleHistoryCount(*archive->chatsList());
			const auto statePreservedAfterRedate
				= DesktopScaleChatListStatePreserved(mainBeforeRedate,
													 *data.chatsList(), true,
													 "main-after-redate", false)
				  && DesktopScaleChatListStatePreserved(
					  archiveBefore, *archive->chatsList(), false,
					  "archive-after-redate", false);
			if ((loadedAfterRedate != loadedAfter) || !redatedOrderMatches
				|| !movedDownPastSeveral || !movedUpPastSeveral
				|| !movingDownEventExists || !movingUpEventExists
				|| !movementBatchMatches || !newestArchivePreviewMatches
				|| !archiveOrderMatches || !statePreservedAfterRedate) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: re-dating dialogs changed "
					"sort order or list state.\n");
				return false;
			}
			return true;
		},
		reuseAccount);
	if (!passed) {
		std::fprintf(stderr,
					 "Desktop scale check failed: dialogs state regression.\n");
	}
	return passed;
}

struct DesktopScaleContactsSample final {
	DesktopScaleActionSample loaded;
	DesktopScaleActionSample changedAndFound;
	DesktopScaleActionSample removed;
};

[[nodiscard]] MTPcontacts_Contacts
DesktopScaleContactsReply(UserId firstId, int totalCount, int offset,
						  int pageSize, bool changeOne,
						  bool shuffleArrival = false, bool isContact = true) {
	auto contacts = QVector<MTPContact>();
	auto users = QVector<MTPUser>();
	const auto responseCount = changeOne ? 1 : pageSize;
	contacts.reserve(responseCount);
	users.reserve(responseCount);
	for (auto i = 0; i != responseCount; ++i) {
		const auto arrivalIndex = shuffleArrival ? (i * 7919) % pageSize : i;
		const auto index = offset + arrivalIndex;
		const auto userId = UserId(firstId.bare + index);
		const auto firstName
			= changeOne ? u"UpdatedContact"_q
						: u"Scale Contact %1"_q.arg(index, 5, 10, QChar('0'));
		contacts.push_back(MTP_contact(MTP_long(userId.bare), MTP_boolFalse()));
		users.push_back(
			DesktopScaleUser(userId, firstName, isContact, true,
							 changeOne ? u"NameProbe"_q : QString(),
							 changeOne ? u"ProbeUsername"_q : QString()));
	}
	return MTP_contacts_contacts(MTP_vector<MTPContact>(std::move(contacts)),
								 MTP_int(totalCount),
								 MTP_vector<MTPUser>(std::move(users)));
}

[[nodiscard]] DesktopScaleContactsSample
RunDesktopScaleContacts(not_null<Main::Account *> account, int count,
						UserId firstId) {
	auto result = DesktopScaleContactsSample();
	const auto created = [&] {
		auto &session = account->session();
		auto &data = session.data();
		if (!data.contactsList()->empty()) {
			std::fprintf(stderr,
						 "Desktop scale check failed: contacts list was not "
						 "reset before the trial.\n");
			return false;
		}
		auto unrelatedCapture = ChannelSaveRequestCapture{
			.instance = &account->mtp(),
		};
		auto unrelatedCallbacks = MTP::ResponseHandler();
		const auto contactsRequest = MTP::details::SerializedRequest::Serialize(
			MTPcontacts_GetContacts(MTP_long(0)));
		{
			const auto restoreCapture = gsl::finally(
				[previous = std::exchange(gChannelSaveRequestCapture,
										  &unrelatedCapture)] {
					gChannelSaveRequestCapture = previous;
				});
			if (CaptureChannelSaveRequestForRegressionTest(
					&account->mtp(), 1, contactsRequest, unrelatedCallbacks)) {
				std::fprintf(stderr,
							 "Desktop scale check failed: "
							 "unapproved contacts request "
							 "was intercepted by a non-scale capture.\n");
				return false;
			}
		}
		if (!unrelatedCapture.requests.empty()) {
			std::fprintf(stderr, "Desktop scale check failed: "
								 "unrelated request capture "
								 "captured contacts.getContacts "
								 "without scale opt-in.\n");
			return false;
		}
		auto peerPhotoCapture = ChannelSaveRequestCapture{
			.instance = &account->mtp(),
			.peerPhotoUploadOnly = true,
		};
		auto peerPhotoCallbacks = MTP::ResponseHandler();
		{
			const auto restoreCapture = gsl::finally(
				[previous = std::exchange(gChannelSaveRequestCapture,
										  &peerPhotoCapture)] {
					gChannelSaveRequestCapture = previous;
				});
			if (!CaptureChannelSaveRequestForRegressionTest(
					&account->mtp(), 2, contactsRequest, peerPhotoCallbacks)) {
				std::fprintf(stderr,
							 "Desktop scale check failed: peer-photo capture "
							 "did not swallow contacts.getContacts.\n");
				return false;
			}
		}
		if (!peerPhotoCapture.requests.empty()) {
			std::fprintf(stderr,
						 "Desktop scale check failed: peer-photo capture "
						 "retained contacts.getContacts.\n");
			return false;
		}

		data.contactsLoaded() = false;
		auto capture = ChannelSaveRequestCapture{
			.instance = &account->mtp(),
			.desktopScaleContactsOnly = true,
		};
		{
			const auto restoreCapture
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			session.api().requestContacts();
			const auto reply = DesktopScaleContactsReply(firstId, count, 0,
														 count, false, true);
			result.loaded = ApplyDesktopScaleResponse<MTPcontacts_GetContacts>(
				capture, mtpc_contacts_getContacts, reply, [&] {
					return WaitForRegressionCondition(
						[&] {
							return data.contactsList()->size() == count
								   && data.contactsLoaded().current();
						},
						5000);
				});
		}
		if (!result.loaded.passed) {
			std::fprintf(stderr,
						 "Desktop scale check failed: contacts.getContacts did "
						 "not load %d contacts.\n",
						 count);
			return false;
		}
		auto position = 0;
		for (const auto &row : *data.contactsList()) {
			const auto history = row->history();
			if (!history
				|| history->peer->id
					   != peerFromUser(UserId(firstId.bare + position))) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: contacts were not kept "
					"in name order at position %llu.\n",
					static_cast<unsigned long long>(position));
				return false;
			}
			++position;
		}
		auto coldSearchList
			= Dialogs::IndexedList(Dialogs::SortMode::Name, 0,
								   Dialogs::IndexedList::PrefixSearch::Enabled);
		coldSearchList.reserve(count);
		for (const auto &row : data.contactsList()->all()) {
			coldSearchList.addByName(row->key());
		}
		auto indexReadyNotified = false;
		auto indexReadyLifetime = rpl::lifetime();
		coldSearchList.searchIndexReadyChanges() | rpl::take(1)
			| rpl::on_next([&] { indexReadyNotified = true; },
						   indexReadyLifetime);
		const auto coldLookup = MeasureDesktopScaleAction([&] {
			const auto found = coldSearchList.filtered(QStringList{u"sca"_q});
			return found.empty() && !coldSearchList.searchIndexReady();
		});
		if (!coldLookup.passed || !coldLookup.nanoseconds
			|| (*coldLookup.nanoseconds >= 50'000'000)
			|| !coldLookup.mainThreadStepsOverBudget
			|| (*coldLookup.mainThreadStepsOverBudget != 0)) {
			std::fprintf(stderr,
						 "Desktop scale check failed: cold contact search was "
						 "not nonblocking.\n");
			return false;
		}
		while (coldSearchList.indexSome(100)) {
		}
		if (!indexReadyNotified) {
			std::fprintf(stderr,
						 "Desktop scale check failed: completed contact search "
						 "index did not notify waiters.\n");
			return false;
		}
		const auto coldRows = coldSearchList.filtered(QStringList{u"sca"_q});
		if (int(coldRows.size()) != count) {
			std::fprintf(stderr,
						 "Desktop scale check failed: the completed cold "
						 "contact search returned %llu rows, expected %d.\n",
						 static_cast<unsigned long long>(coldRows.size()),
						 count);
			return false;
		}
		for (auto i = 0; i != count; ++i) {
			const auto history = coldRows[i]->history();
			if (!history
				|| history->peer->id
					   != peerFromUser(UserId(firstId.bare + i))) {
				return false;
			}
		}
		if (!WaitForRegressionCondition(
				[&] { return data.contactsNoChatsList()->searchIndexReady(); },
				5000)) {
			std::fprintf(stderr,
						 "Desktop scale check failed: the contacts without "
						 "chats index was not built after the load.\n");
			return false;
		}
		if (int(data.contactsNoChatsList()
					->filtered(QStringList{u"sca"_q})
					.size())
			!= count) {
			std::fprintf(stderr,
						 "Desktop scale check failed: the contacts without "
						 "chats list did not find every contact.\n");
			return false;
		}
		if (!WaitForRegressionCondition(
				[&] { return data.contactsList()->searchIndexReady(); },
				5000)) {
			std::fprintf(stderr,
						 "Desktop scale check failed: the contact name index "
						 "was not built after the load.\n");
			return false;
		}
		const auto shortPrefixRows
			= data.contactsList()->filtered(QStringList{u"sca"_q});
		if (int(shortPrefixRows.size()) != count) {
			std::fprintf(
				stderr,
				"Desktop scale check failed: the short contact prefix "
				"returned %llu rows, expected %d.\n",
				static_cast<unsigned long long>(shortPrefixRows.size()), count);
			return false;
		}
		for (auto i = 0; i != count; ++i) {
			const auto history = shortPrefixRows[i]->history();
			if (!history
				|| history->peer->id
					   != peerFromUser(UserId(firstId.bare + i))) {
				std::fprintf(stderr,
							 "Desktop scale check failed: short-prefix "
							 "contacts were not "
							 "in name order at position %d.\n",
							 i);
				return false;
			}
		}

		const auto changedIndex = count / 2;
		data.contactsLoaded() = false;
		auto updateCapture = ChannelSaveRequestCapture{
			.instance = &account->mtp(),
			.desktopScaleContactsOnly = true,
		};
		{
			const auto restoreCapture = gsl::finally(
				[previous
				 = std::exchange(gChannelSaveRequestCapture, &updateCapture)] {
					gChannelSaveRequestCapture = previous;
				});
			session.api().requestContacts();
			const auto changedReply = DesktopScaleContactsReply(
				firstId, count, changedIndex, 1, true);
			auto changedAndFound = ApplyDesktopScaleResponse<
				MTPcontacts_GetContacts>(
				updateCapture, mtpc_contacts_getContacts, changedReply, [&] {
					const auto updated = WaitForRegressionCondition(
						[&] {
							const auto userId
								= UserId(firstId.bare + changedIndex);
							const auto user = data.userLoaded(userId);
							return user && user->isContact()
								   && (user->firstName == u"UpdatedContact"_q);
						},
						5000, 1);
					if (!updated) {
						return false;
					}
					const auto userId = UserId(firstId.bare + changedIndex);
					const auto foundBy = [&](const QString &word) {
						const auto found
							= data.contactsList()->filtered(QStringList{word});
						return (found.size() == 1) && found.front()->history()
							   && (found.front()->history()->peer->id
								   == peerFromUser(userId));
					};
					if (!foundBy(u"updatedcontact"_q) || !foundBy(u"upd"_q)
						|| !foundBy(u"nameprobe"_q)
						|| !foundBy(u"probeusername"_q)
						|| !data.contactsList()
								->filtered(QStringList{u"updatedcx"_q})
								.empty()) {
						return false;
					}
					const auto movedToEnd
						= data.contactsList()->all().rows().back()->history();
					if (!movedToEnd
						|| movedToEnd->peer->id != peerFromUser(userId)) {
						std::fprintf(stderr, "Desktop scale check "
											 "failed: renamed contact "
											 "did not move to the end "
											 "of the name list.\n");
						return false;
					}
					const auto query = QStringList{u"upd"_q};
					const auto expected = peerFromUser(userId);
					for (auto i = 0; i != kDesktopScaleContactLookupsPerSample;
						 ++i) {
						const auto found = data.contactsList()->filtered(query);
						if ((found.size() != 1) || !found.front()->history()
							|| (found.front()->history()->peer->id
								!= expected)) {
							return false;
						}
					}
					return true;
				});
			result.changedAndFound = std::move(changedAndFound);
		}
		if (!result.changedAndFound.passed) {
			std::fprintf(
				stderr,
				"Desktop scale check failed: updated contact could not be "
				"found by its new names among %d contacts.\n",
				count);
		}
		const auto oldPrefixRows
			= data.contactsList()->filtered(QStringList{u"sca"_q});
		if (int(oldPrefixRows.size()) != count - 1) {
			return false;
		}
		for (auto i = 0; i != count - 1; ++i) {
			const auto originalIndex = i < changedIndex ? i : i + 1;
			const auto history = oldPrefixRows[i]->history();
			if (!history
				|| history->peer->id
					   != peerFromUser(UserId(firstId.bare + originalIndex))) {
				std::fprintf(stderr,
							 "Desktop scale check failed: old first-letter "
							 "query "
							 "returned the wrong row at position %d.\n",
							 i);
				return false;
			}
		}
		data.contactsLoaded() = false;
		auto removeCapture = ChannelSaveRequestCapture{
			.instance = &account->mtp(),
			.desktopScaleContactsOnly = true,
		};
		{
			const auto restoreCapture = gsl::finally(
				[previous
				 = std::exchange(gChannelSaveRequestCapture, &removeCapture)] {
					gChannelSaveRequestCapture = previous;
				});
			session.api().requestContacts();
			const auto removedReply = DesktopScaleContactsReply(
				firstId, count, changedIndex, 1, true, false, false);
			result.removed = ApplyDesktopScaleResponse<MTPcontacts_GetContacts>(
				removeCapture, mtpc_contacts_getContacts, removedReply, [&] {
					const auto removed = WaitForRegressionCondition(
						[&] {
							const auto user = data.userLoaded(
								UserId(firstId.bare + changedIndex));
							return user && !user->isContact()
								   && data.contactsList()->size() == count - 1;
						},
						5000);
					if (!removed) {
						return false;
					}
					return data.contactsList()
							   ->filtered(QStringList{u"updatedcontact"_q})
							   .empty()
						   && data.contactsList()
								  ->filtered(QStringList{u"upd"_q})
								  .empty()
						   && data.contactsList()
								  ->filtered(QStringList{u"nameprobe"_q})
								  .empty()
						   && data.contactsList()
								  ->filtered(QStringList{u"nam"_q})
								  .empty()
						   && data.contactsList()
								  ->filtered(QStringList{u"probeusername"_q})
								  .empty()
						   && data.contactsList()
								  ->filtered(QStringList{u"pro"_q})
								  .empty();
				});
		}
		if (!result.removed.passed) {
			std::fprintf(stderr,
						 "Desktop scale check failed: removed contact remained "
						 "in name or prefix indexes.\n");
		}
		return result.loaded.passed && result.changedAndFound.passed
			   && result.removed.passed;
	}();
	if (!created) {
		result.loaded.passed = false;
		result.changedAndFound.passed = false;
		result.removed.passed = false;
	}
	return result;
}

[[nodiscard]] bool ResetDesktopScaleContacts(not_null<Main::Account *> account,
											 UserId firstId, int count) {
	auto &data = account->session().data();
	auto users = QVector<MTPUser>();
	users.reserve(count);
	// Remove rows in reverse name order so each indexed-vector erase is at
	// the end.
	for (auto i = count; i != 0; --i) {
		const auto index = i - 1;
		users.push_back(DesktopScaleUser(
			UserId(firstId.bare + index),
			u"Scale Contact %1"_q.arg(index, 5, 10, QChar('0')), false, true));
	}
	data.processUsers(MTP_vector<MTPUser>(std::move(users)));
	const auto empty = WaitForRegressionCondition(
		[&] { return data.contactsList()->empty(); }, 5000);
	if (!empty) {
		std::fprintf(stderr,
					 "Desktop scale check failed: could not reset contacts "
					 "between trials.\n");
		return false;
	}
	data.contactsLoaded() = false;
	return true;
}

[[nodiscard]] DesktopScaleActionSample MedianDesktopScaleContactAction(
	const std::vector<DesktopScaleContactsSample> &samples,
	DesktopScaleActionSample DesktopScaleContactsSample::*action) {
	auto result = DesktopScaleActionSample();
	auto times = std::vector<qint64>();
	auto stalls = std::vector<quint64>();
	result.passed = !samples.empty();
	for (const auto &sample : samples) {
		const auto &value = sample.*action;
		result.passed = result.passed && value.passed;
		if (value.nanoseconds) {
			times.push_back(*value.nanoseconds);
		} else {
			result.passed = false;
		}
		if (value.mainThreadStepsOverBudget) {
			stalls.push_back(*value.mainThreadStepsOverBudget);
		} else {
			result.passed = false;
		}
	}
	if (times.size() == samples.size()) {
		ranges::sort(times);
		result.nanoseconds = times[times.size() / 2];
	}
	if (stalls.size() == samples.size()) {
		result.mainThreadStepsOverBudget
			= *std::max_element(stalls.begin(), stalls.end());
	}
	return result;
}

[[nodiscard]] DesktopScaleContactsSample
RunDesktopScaleContactTrials(Main::Domain &domain, int count, UserId firstId,
							 Main::Account *reuseAccount = nullptr) {
	auto samples = std::vector<DesktopScaleContactsSample>();
	const auto created = WithDesktopScaleAccount(
		domain, UserId(firstId.bare - 1),
		[&](auto account) {
			samples.reserve(kDesktopScaleContactTrials);
			for (auto trial = 0; trial != kDesktopScaleContactTrials; ++trial) {
				const auto trialFirstId
					= UserId(firstId.bare + trial * (count + 1'000));
				samples.push_back(
					RunDesktopScaleContacts(account, count, trialFirstId));
				if (!ResetDesktopScaleContacts(account, trialFirstId, count)) {
					return false;
				}
			}
			return true;
		},
		reuseAccount);
	if (!created) {
		for (auto &sample : samples) {
			sample.loaded.passed = false;
			sample.changedAndFound.passed = false;
			sample.removed.passed = false;
		}
	}
	return {
		.loaded = MedianDesktopScaleContactAction(
			samples, &DesktopScaleContactsSample::loaded),
		.changedAndFound = MedianDesktopScaleContactAction(
			samples, &DesktopScaleContactsSample::changedAndFound),
		.removed = MedianDesktopScaleContactAction(
			samples, &DesktopScaleContactsSample::removed),
	};
}

class DesktopScaleSearchDelegate final : public PeerListSearchDelegate {
  public:
	void peerListSearchAddRow(not_null<PeerData *> peer) override {
		_rows.push_back(peer->id);
	}
	void peerListSearchAddRow(PeerListRowId) override {}
	void peerListSearchRefreshRows() override {}

	[[nodiscard]] size_t rowsCount() const { return _rows.size(); }

  private:
	std::vector<PeerId> _rows;
};

[[nodiscard]] bool
RunAddParticipantsSearchIndexRegression(Main::Account *account) {
	const auto fail = [](const char *reason) {
		std::fprintf(
			stderr, "Desktop scale check failed: add-participants search %s.\n",
			reason);
		return false;
	};
	auto &data = account->session().data();
	const auto firstId = UserId(9'001'000);
	auto users = QVector<MTPUser>();
	users.push_back(
		DesktopScaleUser(firstId, u"SearchOnce Contact A"_q, true, true));
	users.push_back(DesktopScaleUser(UserId(firstId.bare + 1),
									 u"SearchOnce Contact B"_q, true, true));
	users.push_back(DesktopScaleUser(UserId(firstId.bare + 2),
									 u"Unrelated Member"_q, false));
	data.processUsers(MTP_vector<MTPUser>(std::move(users)));
	const auto contacts = data.contactsNoChatsList();
	if (!WaitForRegressionCondition([&] { return contacts->size() == 2; }, 5000,
									1)) {
		return fail("new contacts were not added to the index");
	}

	const auto chat = data.chat(ChatId(9'001'000));
	chat->participants.emplace(data.user(UserId(firstId.bare + 2)));
	const auto peer = not_null<PeerData *>(static_cast<PeerData *>(&*chat));
	auto additional
		= ParticipantsAdditionalData(peer, ParticipantsRole::Members);
	auto controller = AddSpecialBoxSearchController(peer, &additional);
	auto delegate = DesktopScaleSearchDelegate();
	controller.setDelegate(&delegate);
	controller.searchQuery(u"searchonce"_q);
	const auto indexReadyBeforeSearch = contacts->searchIndexReady();
	if (!controller.loadMoreRows() || !controller.loadMoreRows()
		|| (!indexReadyBeforeSearch && delegate.rowsCount() != 0)) {
		return fail("did not wait for the contact index");
	}
	if (!WaitForRegressionCondition(
			[&] {
				return contacts->searchIndexReady()
					   && delegate.rowsCount() == 2;
			},
			5000, 1)) {
		return fail("did not append the initial matching contacts");
	}

	auto lateUser = QVector<MTPUser>();
	lateUser.push_back(DesktopScaleUser(UserId(firstId.bare + 3),
										u"SearchOnce Contact C"_q, true, true));
	data.processUsers(MTP_vector<MTPUser>(std::move(lateUser)));
	if (!WaitForRegressionCondition([&] { return contacts->size() == 3; }, 5000,
									1)) {
		return fail("new contact was not added to the index");
	}
	const auto reindexed = WaitForRegressionCondition(
		[&] { return contacts->searchIndexReady(); }, 5000, 1);
	if (!reindexed) {
		return fail("did not rebuild after a contact was added");
	} else if (delegate.rowsCount() != 2) {
		return fail("appended duplicate rows after the query completed");
	}

	const auto restoredHistory = data.history(peerFromUser(firstId));
	restoredHistory->clearFolder();
	data.refreshChatListEntry(restoredHistory);
	if (contacts->filtered(QStringList{u"sea"_q}).size() != 2) {
		return fail(
			"kept a contact in the no-chats search after adding its chat");
	}
	data.removeChatListEntry(restoredHistory);
	if (!WaitForRegressionCondition(
			[&] {
				if (!contacts->searchIndexReady()) {
					return false;
				}
				const auto rows = contacts->filtered(QStringList{u"sea"_q});
				return (rows.size() == 3)
					   && ranges::any_of(rows, [&](const auto &row) {
							  const auto history = row->history();
							  return history
									 && (history->peer->id
										 == peerFromUser(firstId));
						  });
			},
			5000, 1)) {
		return fail("did not restore contact search after deleting its chat");
	}
	return true;
}

[[nodiscard]] MTPDocument DesktopScaleVideoDocument(int64 id) {
	const auto video = MTP_documentAttributeVideo(
		MTP_flags(0), MTP_double(1.), MTP_int(160), MTP_int(120), MTPint(),
		MTPdouble(), MTPstring());
	return MTP_document(MTP_flags(0), MTP_long(id), MTP_long(0), MTP_bytes(),
						MTP_int(1), MTP_string("video/mp4"), MTP_long(1024),
						MTP_vector<MTPPhotoSize>(0), MTPVector<MTPVideoSize>(),
						MTP_int(1), MTP_vector<MTPDocumentAttribute>({video}));
}

#if !defined Q_OS_WIN && !defined Q_OS_MAC
using DesktopScaleStartDirectoryCount = void (*)();
using DesktopScaleStopDirectoryCount = uint64_t (*)();

template <typename Function>
[[nodiscard]] Function ResolveDesktopScaleCounter(const char *name) {
	const auto address = dlsym(RTLD_DEFAULT, name);
	auto result = Function();
	static_assert(sizeof(result) == sizeof(address));
	if (address) {
		std::memcpy(&result, &address, sizeof(result));
	}
	return result;
}
#endif // !Q_OS_WIN && !Q_OS_MAC

[[nodiscard]] DesktopScaleFsSample RunDesktopScaleGroupMediaHistoryPage(
	Main::Domain &domain, int alreadyLoaded, UserId selfId, UserId senderId,
	ChannelId channelId, Main::Account *reuseAccount = nullptr,
	Window::SessionController *windowController = nullptr) {
	auto sample = DesktopScaleFsSample();
#if !defined Q_OS_WIN && !defined Q_OS_MAC
	const auto startCounting
		= ResolveDesktopScaleCounter<DesktopScaleStartDirectoryCount>(
			"DesktopScaleCheckStartDirectoryCount");
	const auto stopCounting
		= ResolveDesktopScaleCounter<DesktopScaleStopDirectoryCount>(
			"DesktopScaleCheckStopDirectoryCount");
	if (!startCounting || !stopCounting) {
		std::fprintf(stderr, "Desktop scale check failed: directory counter "
							 "preload is missing.\n");
		return sample;
	}
	constexpr auto kHistoryCount = 200'000;
	const auto created = WithDesktopScaleAccount(
		domain, selfId,
		[&](auto account) {
			auto &session = account->session();
			auto &data = session.data();
			data.processUsers(MTP_vector<MTPUser>({
				DesktopScaleUser(senderId, u"Scale group sender"_q, false),
			}));
			const auto channel = data.processChats(MTP_vector<MTPChat>({
				DesktopScaleGroup(channelId),
			}));
			if (!channel || !channel->asChannel()) {
				std::fprintf(stderr, "Desktop scale check failed: group "
									 "fixture was not loaded.\n");
				return false;
			}
			const auto peerId = peerFromChannel(channelId);
			const auto history = data.history(peerId);
			if (!windowController
				|| (&windowController->session() != &session)) {
				std::fprintf(stderr, "Desktop scale check failed: group "
									 "window is unavailable.\n");
				return false;
			}
			const auto firstLoadedId = MsgId(kHistoryCount - alreadyLoaded + 1);
			if (!SeedDesktopScaleHistory(history, firstLoadedId, alreadyLoaded,
										 senderId, true)) {
				return false;
			}
			const auto historyWidget = DesktopScaleShowHistory(
				not_null<Window::SessionController *>(windowController),
				history, ShowAtTheEndMsgId);
			if (!historyWidget) {
				return false;
			}

			auto capture = ChannelSaveRequestCapture{
				.instance = &account->mtp(),
				.desktopScaleDataQueriesOnly = true,
			};
			const auto restoreCapture
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			historyWidget->loadMessages();
			const auto firstPageId = firstLoadedId.bare - kDesktopScalePageSize;
			auto messages = QVector<MTPMessage>();
			messages.reserve(kDesktopScalePageSize);
			for (auto id = firstLoadedId.bare - 1; id >= firstPageId; --id) {
				messages.push_back(DesktopScaleTimelineMessage(
					peerId, senderId, MsgId(id), int(id), true));
			}
			const auto reply = DesktopScaleMessagesReply(std::move(messages),
														 kHistoryCount, true);
			static_cast<DesktopScaleActionSample &>(sample)
				= ApplyDesktopScaleResponse<MTPmessages_GetHistory>(
					capture, mtpc_messages_getHistory, reply,
					[] { return true; }, [&] { startCounting(); },
					[&] { sample.directoryEnumerations = stopCounting(); });

			auto pageApplied = true;
			int64 firstMissingPageId = 0;
			auto photos = 0;
			auto documents = 0;
			for (auto id = firstPageId; id != firstLoadedId.bare; ++id) {
				const auto item = data.message(peerId, MsgId(id));
				if (!item || !item->mainView() || !item->media()) {
					pageApplied = false;
					if (!firstMissingPageId) {
						firstMissingPageId = id;
					}
					continue;
				}
				photos += (item->media()->photo() != nullptr);
				documents += (item->media()->document() != nullptr);
			}
			if (!pageApplied) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: group media page did not "
					"apply media for message %lld.\n",
					static_cast<long long>(firstMissingPageId));
			}
			const auto mediaCountsMatch
				= (photos == kDesktopScalePageSize / 2)
				  && (documents == kDesktopScalePageSize / 2);
			if (!mediaCountsMatch) {
				std::fprintf(
					stderr,
					"Desktop scale check failed: group media page expected "
					"%d photos and %d documents, found %d and %d.\n",
					kDesktopScalePageSize / 2, kDesktopScalePageSize / 2,
					photos, documents);
			}
			const auto historyCountMatches
				= DesktopScaleHistoryBlockItemCountMatches(
					history, alreadyLoaded + kDesktopScalePageSize,
					"group media page");
			const auto directoryCountMatches
				= sample.directoryEnumerations == 0;
			if (!directoryCountMatches) {
				if (sample.directoryEnumerations) {
					std::fprintf(
						stderr,
						"Desktop scale check failed: group media page made "
						"%llu directory enumerations; expected 0.\n",
						static_cast<unsigned long long>(
							*sample.directoryEnumerations));
				} else {
					std::fprintf(stderr,
								 "Desktop scale check failed: group media page "
								 "directory "
								 "enumeration count was unavailable.\n");
				}
			}
			sample.passed = sample.passed && pageApplied && mediaCountsMatch
							&& historyCountMatches && directoryCountMatches;
			return sample.passed;
		},
		reuseAccount);
	if (!created) {
		sample.passed = false;
	}
#else
	(void)domain;
	(void)alreadyLoaded;
	(void)selfId;
	(void)senderId;
	(void)channelId;
	(void)reuseAccount;
	(void)windowController;
#endif // !Q_OS_WIN && !Q_OS_MAC
	return sample;
}

[[nodiscard]] DesktopScaleFsSample
MeasureDesktopScaleCache(not_null<Main::Account *> account, int entryCount,
						 int alreadySeeded, int64 firstDocumentId) {
	auto sample = DesktopScaleFsSample();
#if defined(Q_OS_LINUX)
	const auto startCounting
		= ResolveDesktopScaleCounter<DesktopScaleStartDirectoryCount>(
			"DesktopScaleCheckStartDirectoryCount");
	const auto stopCounting
		= ResolveDesktopScaleCounter<DesktopScaleStopDirectoryCount>(
			"DesktopScaleCheckStopDirectoryCount");
	if (!startCounting || !stopCounting) {
		std::fprintf(stderr, "Desktop scale check failed: directory counter "
							 "preload is missing.\n");
		return sample;
	}
	auto &data = account->session().data();
	auto *cache = data.cacheIfAllowed();
	if (!cache) {
		std::fprintf(
			stderr,
			"Desktop scale check failed: thumbnail cache is unavailable.\n");
		return sample;
	}
	const auto requiredEntries = alreadySeeded + kDesktopScaleThumbnailReads;
	if (entryCount < requiredEntries) {
		std::fprintf(
			stderr,
			"Desktop scale check failed: cache seed has %d entries, but %d "
			"are required (already seeded %d plus %d thumbnail reads).\n",
			entryCount, requiredEntries, alreadySeeded,
			kDesktopScaleThumbnailReads);
		return sample;
	}
	auto documents = std::vector<not_null<DocumentData *>>();
	documents.reserve(kDesktopScaleThumbnailReads);
	for (auto i = 0; i != kDesktopScaleThumbnailReads; ++i) {
		const auto document = data.processDocument(
			DesktopScaleVideoDocument(firstDocumentId + i));
		if (!document->isVideoFile()) {
			std::fprintf(stderr,
						 "Desktop scale check failed: document %lld is "
						 "not a video.\n",
						 static_cast<long long>(firstDocumentId + i));
			return sample;
		}
		documents.push_back(document);
	}
	for (auto i = 0;
		 i != entryCount - alreadySeeded - kDesktopScaleThumbnailReads; ++i) {
		cache->put(Data::DocumentThumbCacheKey(
					   1, uint64(100'000'000 + alreadySeeded + i)),
				   QByteArray("cache-entry"));
	}
	for (const auto &document : documents) {
		cache->put(document->goodThumbnailCacheKey(),
				   QByteArray("cached-thumbnail"));
	}
	cache->sync();
	if (!CachePayloadMatches(*cache, documents.front()->goodThumbnailCacheKey(),
							 QByteArray("cached-thumbnail"))) {
		std::fprintf(
			stderr,
			"Desktop scale check failed: cached thumbnail payload did not "
			"match for the %d-entry scenario.\n",
			entryCount);
		return sample;
	}
	auto stats = std::optional<Storage::Cache::Database::Stats>();
	auto statsLifetime = rpl::lifetime();
	data.cacheStatsOnMain(false)
		| rpl::on_next(
			[&](Storage::Cache::Database::Stats &&value) {
				stats = std::move(value);
			},
			statsLifetime);
	const auto entryCountMatches = WaitForRegressionCondition([&] {
		return stats && (quint64(stats->full.count) == quint64(entryCount));
	});
	if (!entryCountMatches) {
		if (stats) {
			std::fprintf(
				stderr,
				"Desktop scale check failed: cache entry count was %llu, "
				"expected %d.\n",
				static_cast<unsigned long long>(stats->full.count), entryCount);
		} else {
			std::fprintf(
				stderr,
				"Desktop scale check failed: could not read actual cache "
				"entry count for the %d-entry scenario.\n",
				entryCount);
		}
		return sample;
	}

	SettleDesktopScaleWatchdog();
	const auto stallsBefore = Core::UiStallWatchdog::StallCount();
	startCounting();
	auto timer = QElapsedTimer();
	timer.start();
	for (const auto &document : documents) {
		Data::DocumentMedia::CheckGoodThumbnail(document);
	}
	const auto completed = WaitForRegressionCondition(
		[&] {
			return ranges::all_of(documents, [](const auto document) {
				return document->goodThumbnailChecked();
			});
		},
		15'000);
	if (!completed) {
		std::fprintf(
			stderr,
			"Desktop scale check failed: waiting 15000 ms for %d cached "
			"thumbnails at %d cache entries timed out.\n",
			kDesktopScaleThumbnailReads, entryCount);
	}
	sample.nanoseconds = timer.nsecsElapsed();
	sample.directoryEnumerations = stopCounting();
	SettleDesktopScaleWatchdog();
	sample.mainThreadStepsOverBudget
		= Core::UiStallWatchdog::StallCount() - stallsBefore;
	sample.passed = completed && (sample.directoryEnumerations == 0);
#else
	(void)account;
	(void)entryCount;
	(void)alreadySeeded;
	(void)firstDocumentId;
#endif // Q_OS_LINUX
	return sample;
}

[[nodiscard]] DesktopScaleCacheSamples
RunDesktopScaleCache(Main::Domain &domain, UserId selfId) {
	auto samples = DesktopScaleCacheSamples();
#if defined(Q_OS_LINUX)
	const auto created
		= WithDesktopScaleAccount(domain, selfId, [&](auto account) {
			  samples.one
				  = MeasureDesktopScaleCache(account, 500, 0, 50'000'000);
			  if (!samples.one.passed) {
				  return false;
			  }
			  samples.hundred
				  = MeasureDesktopScaleCache(account, 50'000, 500, 60'000'000);
			  return samples.hundred.passed;
		  });
	if (!created) {
		samples.one.passed = false;
		samples.hundred.passed = false;
	}
#else
	(void)domain;
	(void)selfId;
#endif // Q_OS_LINUX
	return samples;
}

} // namespace

#ifdef TDESKTOP_LIFECYCLE_REGRESSION
std::optional<qint64> ThreadCpuTimeNanosecondsForRegressionTest() {
	return MainThreadCpuTimeNanoseconds();
}

std::optional<qint64> ProcessCpuTimeNanosecondsForRegressionTest() {
	return ProcessCpuTimeNanoseconds();
}
#endif

int RunDialogBatchStateRegression(not_null<Main::Account *> reuseAccount) {
	constexpr auto kDialogs = 128;
	constexpr auto kMessages = 96;
	const auto firstId = UserId(8'200'000);
	const auto passed = WithDesktopScaleAccount(
		Core::App().domain(), UserId(firstId.bare - 1),
		[&](auto account) {
			auto &session = account->session();
			auto &data = session.data();
			auto existingRows = std::vector<Dialogs::Key>();
			for (const auto &row : data.chatsList()->indexed()->all()) {
				existingRows.push_back(row->key());
			}
			for (const auto &key : existingRows) {
				data.removeChatListEntry(key);
			}
			if (!SeedDesktopScaleDialogs(data, firstId, kDialogs)) {
				return false;
			}
			const auto before = DesktopScaleChatListSnapshot(*data.chatsList());
			auto capture = ChannelSaveRequestCapture{
				.instance = &account->mtp(),
				.desktopScaleDataQueriesOnly = true,
			};
			const auto restore
				= gsl::finally([previous = std::exchange(
									gChannelSaveRequestCapture, &capture)] {
					  gChannelSaveRequestCapture = previous;
				  });
			session.updates().completeInitialStateForRegressionTest(1);
			session.updates().getDifference();
			const auto date = int(base::unixtime::now()) + kMessages + 10;
			const auto messages = DesktopScaleUpdateBurstMessages(
				firstId, kDialogs, date, kMessages);
			const auto difference = MTP_updates_difference(
				MTP_vector<MTPMessage>(messages),
				MTP_vector<MTPEncryptedMessage>(0), MTP_vector<MTPUpdate>(0),
				MTP_vector<MTPChat>(0), MTP_vector<MTPUser>(0),
				MTP_updates_state(MTP_int(1 + kMessages), MTP_int(0),
								  MTP_int(date + kMessages), MTP_int(0),
								  MTP_int(0)));
			if (!ReplyToCapturedRequestForRegressionTest<
					MTPupdates_GetDifference>(
					capture, 0, mtpc_updates_getDifference, difference)) {
				return false;
			}
			for (auto i = 0; i != kMessages; ++i) {
				if (!data.message(peerFromUser(UserId(firstId.bare + i)),
								  MsgId(kDesktopScaleUpdateMessageBase + i))) {
					return false;
				}
			}
			if (!DesktopScaleUpdateBurstStateMatches(before, *data.chatsList(),
													 firstId, kDialogs,
													 kMessages, false)) {
				return false;
			}
			auto expectedTop = 0;
			auto expectedIndex = 0;
			for (const auto &row : data.chatsList()->indexed()->all()) {
				if ((row->index() != expectedIndex)
					|| (row->top() != expectedTop)) {
					std::fprintf(stderr,
								 "Dialog batch regression failed: row %d has "
								 "index %d and "
								 "top %d, expected index %d and top %d.\n",
								 expectedIndex, row->index(), row->top(),
								 expectedIndex, expectedTop);
					return false;
				}
				expectedTop += row->height();
				++expectedIndex;
			}
			return expectedIndex == kDialogs;
		},
		reuseAccount.get());
	if (passed) {
		std::fprintf(stderr, "DIALOG_BATCH_STATE_PASS\n");
	}
	return passed ? 0 : 1;
}

int RunDesktopScaleCheck() {
#if defined(Q_OS_LINUX)
	auto &app = Core::App();
	auto &domain = app.domain();
	auto dialogsOne = DesktopScaleActionSample();
	auto searchOne = DesktopScaleSearchUpdateSamples();
	auto dialogsState = false;
	const auto dialogsOneCreated
		= WithDesktopScaleAccount(domain, UserId(999'999), [&](auto account) {
			  const auto firstId = UserId(1'000'000);
			  constexpr auto kLoadedDialogs = 50;
			  dialogsOne = RunDesktopScaleDialogs(domain, kLoadedDialogs,
												  firstId, account.get());
			  auto &data = account->session().data();
			  for (auto i = 0; i != kDesktopScalePageSize; ++i) {
				  const auto pagePeer
					  = peerFromUser(UserId(firstId.bare + kLoadedDialogs + i));
				  data.removeChatListEntry(data.history(pagePeer));
			  }
			  const auto actualDialogCount
				  = data.chatsList()->indexed()->size();
			  if (actualDialogCount != kLoadedDialogs) {
				  std::fprintf(stderr,
							   "Desktop scale check failed: dialogsOne cleanup "
							   "expected %d loaded dialogs, found %d.\n",
							   kLoadedDialogs, int(actualDialogCount));
				  return false;
			  }
			  searchOne = RunDesktopScaleSearchAndUpdates(
				  domain, 50, UserId(999'999), firstId, account.get());
			  auto existingKeys = std::vector<Dialogs::Key>();
			  for (const auto &row : data.chatsList()->indexed()->all()) {
				  existingKeys.push_back(row->key());
			  }
			  for (const auto &key : existingKeys) {
				  data.removeChatListEntry(key);
			  }
			  dialogsState
				  = RunDesktopScaleDialogStateRegression(domain, account.get());
			  return searchOne.search.passed && searchOne.updateBurst.passed
					 && dialogsOne.passed && dialogsState;
		  });
	auto dialogsHundred = DesktopScaleActionSample();
	auto searchHundred = DesktopScaleSearchUpdateSamples();
	const auto dialogsHundredCreated
		= WithDesktopScaleAccount(domain, UserId(1'999'999), [&](auto account) {
			  dialogsHundred = RunDesktopScaleDialogs(
				  domain, 4'900, UserId(2'000'000), account.get());
			  searchHundred = RunDesktopScaleSearchAndUpdates(
				  domain, 5'000, UserId(9'000'000), UserId(2'000'000),
				  account.get());
			  return dialogsHundred.passed && searchHundred.search.passed
					 && searchHundred.updateBurst.passed;
		  });
	auto contactsOne = DesktopScaleContactsSample();
	auto contactsHundred = DesktopScaleContactsSample();
	auto addParticipantsIndexLifecycle = false;
	const auto contactsCreated
		= WithDesktopScaleAccount(domain, UserId(2'999'999), [&](auto account) {
			  contactsOne = RunDesktopScaleContactTrials(
				  domain, 100, UserId(3'000'000), account.get());
			  contactsHundred = RunDesktopScaleContactTrials(
				  domain, 10'000, UserId(4'000'000), account.get());
			  addParticipantsIndexLifecycle
				  = RunAddParticipantsSearchIndexRegression(account.get());
			  return contactsOne.loaded.passed
					 && contactsOne.changedAndFound.passed
					 && contactsOne.removed.passed
					 && contactsHundred.loaded.passed
					 && contactsHundred.changedAndFound.passed
					 && contactsHundred.removed.passed
					 && addParticipantsIndexLifecycle;
		  });
	const auto cacheSamples = RunDesktopScaleCache(domain, UserId(5'000'000));
	const auto &cacheOne = cacheSamples.one;
	const auto &cacheHundred = cacheSamples.hundred;
	const auto contactResponseWithinBudget
		= contactsHundred.loaded.nanoseconds
		  && (*contactsHundred.loaded.nanoseconds < 500'000'000);
	auto historyOne = DesktopScaleActionSample();
	auto historyHundred = DesktopScaleActionSample();
	auto coldChatOpenOne = DesktopScaleActionSample();
	auto coldChatOpenHundred = DesktopScaleActionSample();
	auto dateOne = DesktopScaleActionSample();
	auto dateHundred = DesktopScaleActionSample();
	const auto historyCreated = WithDesktopScaleAccount(
		domain, UserId(6'000'000), [&](auto account) {
			return WithDesktopScaleWindow(account, [&](auto windowController) {
				coldChatOpenOne = RunDesktopScaleColdChatOpen(
					account, windowController, UserId(6'200'001), 1);
				coldChatOpenHundred = RunDesktopScaleColdChatOpen(
					account, windowController, UserId(6'200'002), 100);
				historyOne = RunDesktopScaleHistoryPage(
					domain, 20, UserId(6'000'000), UserId(6'000'001),
					account.get(), windowController.get());
				historyHundred = RunDesktopScaleHistoryPage(
					domain, 2'000, UserId(6'100'000), UserId(6'100'001),
					account.get(), windowController.get());
				dateOne = RunDesktopScaleDateHistoryPage(
					domain, 20, UserId(7'000'000), UserId(7'000'001),
					account.get(), windowController.get());
				dateHundred = RunDesktopScaleDateHistoryPage(
					domain, 2'000, UserId(7'100'000), UserId(7'100'001),
					account.get(), windowController.get());
				return coldChatOpenOne.passed && coldChatOpenHundred.passed
					   && historyOne.passed && historyHundred.passed
					   && dateOne.passed && dateHundred.passed;
			});
		});
	auto groupOne = DesktopScaleFsSample();
	auto groupHundred = DesktopScaleFsSample();
	auto dialogBatchStatePassed = false;
	const auto groupCreated = WithDesktopScaleAccount(
		domain, UserId(8'000'000), [&](auto account) {
			return WithDesktopScaleWindow(account, [&](auto windowController) {
				groupOne = RunDesktopScaleGroupMediaHistoryPage(
					domain, 20, UserId(8'000'000), UserId(8'000'001),
					ChannelId(8'000'002), account.get(),
					windowController.get());
				groupHundred = RunDesktopScaleGroupMediaHistoryPage(
					domain, 2'000, UserId(8'100'000), UserId(8'100'001),
					ChannelId(8'100'002), account.get(),
					windowController.get());
				dialogBatchStatePassed
					= (RunDialogBatchStateRegression(account) == 0);
				return groupOne.passed && groupHundred.passed;
			});
		});
	const auto printSampleTime = [](const DesktopScaleActionSample &sample) {
		if (sample.nanoseconds) {
			std::printf("%.6f ms", double(*sample.nanoseconds) / 1'000'000.);
		} else {
			std::printf("n/a");
		}
	};
	const auto printRow = [&](const char *name,
							  const DesktopScaleActionSample &one,
							  const DesktopScaleActionSample &hundred) {
		std::printf("| %s | ", name);
		printSampleTime(one);
		std::printf(" | ");
		printSampleTime(hundred);
		std::printf(" | ");
		if (one.nanoseconds && hundred.nanoseconds && (*one.nanoseconds > 0)) {
			std::printf("%.2fx", double(*hundred.nanoseconds)
									 / double(*one.nanoseconds));
		} else {
			std::printf("n/a");
		}
		std::printf(" | 50 ms | calibrating |\n");
	};
	const auto stalls = SumDesktopScaleStalls({
		dialogsOne.mainThreadStepsOverBudget,
		dialogsHundred.mainThreadStepsOverBudget,
		contactsOne.loaded.mainThreadStepsOverBudget,
		contactsHundred.loaded.mainThreadStepsOverBudget,
		contactsOne.changedAndFound.mainThreadStepsOverBudget,
		contactsHundred.changedAndFound.mainThreadStepsOverBudget,
		contactsOne.removed.mainThreadStepsOverBudget,
		contactsHundred.removed.mainThreadStepsOverBudget,
		cacheOne.mainThreadStepsOverBudget,
		cacheHundred.mainThreadStepsOverBudget,
		historyOne.mainThreadStepsOverBudget,
		historyHundred.mainThreadStepsOverBudget,
		coldChatOpenOne.mainThreadStepsOverBudget,
		coldChatOpenHundred.mainThreadStepsOverBudget,
		dateOne.mainThreadStepsOverBudget,
		dateHundred.mainThreadStepsOverBudget,
		groupOne.mainThreadStepsOverBudget,
		groupHundred.mainThreadStepsOverBudget,
		searchOne.search.mainThreadStepsOverBudget,
		searchHundred.search.mainThreadStepsOverBudget,
		searchOne.updateBurst.mainThreadStepsOverBudget,
		searchHundred.updateBurst.mainThreadStepsOverBudget,
	});
	// The dialogs page remains report-only. The 10k contact response is gated.
	const auto blockingStalls = SumDesktopScaleStalls({
		contactsHundred.loaded.mainThreadStepsOverBudget,
		coldChatOpenOne.mainThreadStepsOverBudget,
		coldChatOpenHundred.mainThreadStepsOverBudget,
		historyOne.mainThreadStepsOverBudget,
		historyHundred.mainThreadStepsOverBudget,
		dateOne.mainThreadStepsOverBudget,
		dateHundred.mainThreadStepsOverBudget,
		groupOne.mainThreadStepsOverBudget,
		groupHundred.mainThreadStepsOverBudget,
		searchOne.search.mainThreadStepsOverBudget,
		searchHundred.search.mainThreadStepsOverBudget,
		searchOne.updateBurst.mainThreadStepsOverBudget,
		searchHundred.updateBurst.mainThreadStepsOverBudget,
	});
	const auto passed
		= dialogsOneCreated && dialogsOne.passed && dialogsHundredCreated
		  && dialogsHundred.passed
		  && DesktopScaleDialogsWithinAbsoluteBudget(dialogsOne, dialogsHundred)
		  && dialogsState && contactsOne.loaded.passed
		  && contactsHundred.loaded.passed && contactsOne.changedAndFound.passed
		  && contactsHundred.changedAndFound.passed
		  && contactsOne.removed.passed && contactsHundred.removed.passed
		  && contactsCreated && cacheOne.passed && cacheHundred.passed
		  && coldChatOpenOne.passed && coldChatOpenHundred.passed
		  && historyOne.passed && historyHundred.passed && dateOne.passed
		  && dateHundred.passed && historyCreated && groupOne.passed
		  && groupHundred.passed && searchOne.search.passed && groupCreated
		  && searchHundred.search.passed && searchOne.updateBurst.passed
		  && searchHundred.updateBurst.passed && dialogBatchStatePassed
		  && DesktopScaleUpdateBurstMeasurementsValid(searchOne.updateBurst,
													  searchHundred.updateBurst)
		  && blockingStalls && (*blockingStalls == 0)
		  && contactResponseWithinBudget
		  && (cacheOne.directoryEnumerations == 0)
		  && (cacheHundred.directoryEnumerations == 0)
		  && (groupOne.directoryEnumerations == 0)
		  && (groupHundred.directoryEnumerations == 0);

	std::printf("DESKTOP_SCALE_REPORT_BEGIN\n");
	std::printf(
		"| Scenario | 1x | 100x | Ratio | Absolute budget | Noise band |\n");
	std::printf("| --- | ---: | ---: | ---: | --- | --- |\n");
	printRow("messages.getDialogs page (100 dialogs)", dialogsOne,
			 dialogsHundred);
	printRow("contacts.getContacts full response", contactsOne.loaded,
			 contactsHundred.loaded);
	printRow("contact change + name lookup", contactsOne.changedAndFound,
			 contactsHundred.changedAndFound);
	printRow("contact removal + search cleanup", contactsOne.removed,
			 contactsHundred.removed);
	printRow("cache read x100", cacheOne, cacheHundred);
	printRow("private history page (1M messages; 20 / 2,000 loaded)",
			 historyOne, historyHundred);
	printRow("jump to date in 1M-message history", dateOne, dateHundred);
	printRow("group media page (200K messages; 20 / 2,000 loaded)", groupOne,
			 groupHundred);
	printRow("messages.searchGlobal page (100 hits; 50 / 5,000 dialogs)",
			 searchOne.search, searchHundred.search);
	printRow("updates.getDifference (1,000 messages; 50 / 5,000 dialogs)",
			 searchOne.updateBurst, searchHundred.updateBurst);
	printRow("cold chat open (1 / 100 loaded messages)", coldChatOpenOne,
			 coldChatOpenHundred);
	std::printf("Cold chat open check: %d/2.\n",
				int(coldChatOpenOne.passed) + int(coldChatOpenHundred.passed));
	std::printf("Contacts.getContacts 100x budget (<500 ms): %s\n",
				contactResponseWithinBudget ? "PASS" : "FAIL");
	std::printf("Add-participants index ready subscription: %s\n",
				addParticipantsIndexLifecycle ? "PASS" : "FAIL");
	const auto printEnumerations = [](const std::optional<quint64> &sample) {
		if (sample) {
			std::printf("%llu/100", static_cast<unsigned long long>(*sample));
		} else {
			std::printf("n/a");
		}
	};
	const auto printStallCount = [](const std::optional<quint64> &sample) {
		if (sample) {
			std::printf("%llu", static_cast<unsigned long long>(*sample));
		} else {
			std::printf("n/a");
		}
	};
	std::printf("Directory enumerations per thumbnail cache access: 1x=");
	printEnumerations(cacheOne.directoryEnumerations);
	std::printf(", 100x=");
	printEnumerations(cacheHundred.directoryEnumerations);
	std::printf(".\n");
	std::printf("Directory enumerations during group media page apply "
				"per media item: 1x=");
	printEnumerations(groupOne.directoryEnumerations);
	std::printf(", 100x=");
	printEnumerations(groupHundred.directoryEnumerations);
	std::printf(".\n");
	std::printf("Main-thread steps over 50 ms: dialogs 1x=");
	printStallCount(dialogsOne.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(dialogsHundred.mainThreadStepsOverBudget);
	std::printf("; contacts.getContacts 1x=");
	printStallCount(contactsOne.loaded.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(contactsHundred.loaded.mainThreadStepsOverBudget);
	std::printf("; contact change and lookup 1x=");
	printStallCount(contactsOne.changedAndFound.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(contactsHundred.changedAndFound.mainThreadStepsOverBudget);
	std::printf("; contact removal and cleanup 1x=");
	printStallCount(contactsOne.removed.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(contactsHundred.removed.mainThreadStepsOverBudget);
	std::printf("; thumbnail reads 1x=");
	printStallCount(cacheOne.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(cacheHundred.mainThreadStepsOverBudget);
	std::printf("; private history 1x=");
	printStallCount(historyOne.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(historyHundred.mainThreadStepsOverBudget);
	std::printf("; jump to date 1x=");
	printStallCount(dateOne.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(dateHundred.mainThreadStepsOverBudget);
	std::printf("; group media 1x=");
	printStallCount(groupOne.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(groupHundred.mainThreadStepsOverBudget);
	std::printf("; search 1x=");
	printStallCount(searchOne.search.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(searchHundred.search.mainThreadStepsOverBudget);
	std::printf("; update burst 1x=");
	printStallCount(searchOne.updateBurst.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(searchHundred.updateBurst.mainThreadStepsOverBudget);
	std::printf("; cold chat open 1x=");
	printStallCount(coldChatOpenOne.mainThreadStepsOverBudget);
	std::printf(", 100x=");
	printStallCount(coldChatOpenHundred.mainThreadStepsOverBudget);
	std::printf("; total=");
	printStallCount(stalls);
	std::printf(".\n");
	std::printf(
		"Report-only baseline: contacts.getContacts full response 100x=");
	printSampleTime(contactsHundred.loaded);
	std::printf("/");
	printStallCount(contactsHundred.loaded.mainThreadStepsOverBudget);
	std::printf(" over-50-ms steps.\n");
	std::printf("Blocking main-thread steps over 50 ms: ");
	printStallCount(blockingStalls);
	std::printf(".\n");
	std::printf("Scenario checks: dialogs=%d/%d state=%d contacts=%d/%d "
				"contact change=%d/%d cache=%d/%d.\n",
				int(dialogsOne.passed), int(dialogsHundred.passed),
				int(dialogsState), int(contactsOne.loaded.passed),
				int(contactsHundred.loaded.passed),
				int(contactsOne.changedAndFound.passed),
				int(contactsHundred.changedAndFound.passed),
				int(cacheOne.passed), int(cacheHundred.passed));
	std::printf("Contact removal check: %d/%d.\n",
				int(contactsOne.removed.passed),
				int(contactsHundred.removed.passed));
	std::printf("Dialog batch state regression: %s.\n",
				dialogBatchStatePassed ? "PASS" : "FAIL");
	std::printf(
		"Additional scenario checks: history=%d/%d date=%d/%d group=%d/%d "
		"search=%d/%d updates=%d/%d.\n",
		int(historyOne.passed), int(historyHundred.passed), int(dateOne.passed),
		int(dateHundred.passed), int(groupOne.passed), int(groupHundred.passed),
		int(searchOne.search.passed), int(searchHundred.search.passed),
		int(searchOne.updateBurst.passed),
		int(searchHundred.updateBurst.passed));
	std::printf("Outcome: %s\n", passed ? "PASS" : "FAIL");
	std::printf("DESKTOP_SCALE_REPORT_END\n");
	std::fflush(stdout);
	return passed ? 0 : 1;
#else
	std::fprintf(
		stderr,
		"Desktop scale check is supported only in the Linux unit-test job.\n");
	return 1;
#endif // Q_OS_LINUX
}

void RunCustomEmojiUiSmoke(Fn<void(int)> done) {
	std::fprintf(stderr, "Custom emoji UI smoke: starting.\n");
	const auto fail = [&](const char *reason) {
		std::fprintf(stderr, "Custom emoji UI smoke: FAIL (%s).\n", reason);
		done(1);
	};
	auto &app = Core::App();
	auto &domain = app.domain();
	const auto primary = app.activePrimaryWindow();
	if (!primary) {
		return fail("primary window is missing");
	}

	constexpr auto kSenderId = UserId(724101);
	constexpr auto kRecipientId = UserId(724102);
	constexpr auto kDocumentId = DocumentId(724103);
	const auto sender = domain.add(MTP::Environment::Production);
	sender->mtp().stopForServerEnrollment();
	if (!ConfigurePinnedServer(sender, RegressionServerKey())) {
		return fail("could not pin the sender custom server");
	}
	sender->setSessionUserId(kSenderId);
	if (!sender->createSession(RegressionUser(kSenderId, true, QString()),
							   std::make_unique<Main::SessionSettings>())) {
		return fail("could not create the non-Premium sender session");
	}
	if (sender->session().premium() || sender->session().paidFeaturesSupported()
		|| !sender->mtp().dcOptions().hasCustomServer()) {
		return fail(
			"sender fixture is not a non-Premium custom-server account");
	}
	const auto recipient = domain.add(MTP::Environment::Production);
	recipient->mtp().stopForServerEnrollment();
	if (!ConfigurePinnedServer(recipient, RegressionServerKey())) {
		return fail("could not pin the recipient custom server");
	}
	recipient->setSessionUserId(kRecipientId);
	if (!recipient->createSession(RegressionUser(kRecipientId, true, QString()),
								  std::make_unique<Main::SessionSettings>())) {
		return fail("could not create the non-Premium recipient session");
	}
	if (recipient->session().premium()
		|| recipient->session().paidFeaturesSupported()
		|| !recipient->mtp().dcOptions().hasCustomServer()) {
		return fail(
			"recipient fixture is not a non-Premium custom-server account");
	}
	std::fprintf(stderr, "Custom emoji UI smoke: custom sessions ready.\n");

	domain.activate(sender);
	primary->showAccount(sender);
	primary->firstShow();
	primary->finishFirstShow();
	const auto controller = primary->sessionController();
	if (!controller || (&controller->session() != &sender->session())) {
		return fail("sender session controller was not created");
	}
	auto reactionPicker = Ui::CreateChild<HistoryView::Reactions::Selector>(
		controller->content(), st::reactPanelEmojiPan, controller->uiShow(),
		Data::PossibleItemReactionsRef{.customAllowed = true},
		TextWithEntities(), [](bool) {}, nullptr, nullptr, true);
	reactionPicker->countWidth(st::reactStripMinWidth,
							   controller->content()->width());
	reactionPicker->initGeometry(0);
	reactionPicker->show();
	const auto collapsedHeight = reactionPicker->height();
	Test::Click(reactionPicker,
				QPoint(reactionPicker->width() / 2,
					   reactionPicker->extendTopForCategories()
						   + reactionPicker->marginsForShadow().top()
						   + st::reactStripHeight / 2));
	QCoreApplication::processEvents();
	if (reactionPicker->height() <= collapsedHeight) {
		return fail("custom-server reaction picker did not expand");
	}
	reactionPicker->hide();
	std::fprintf(stderr, "Custom emoji UI smoke: reaction picker expanded.\n");

	const auto emoji = sender->session().data().processDocument(
		RegressionCustomEmojiDocument(static_cast<int64>(kDocumentId)));
	if (!emoji->isPremiumEmoji() || !emoji->sticker()
		|| emoji->sticker()->setType != Data::StickersType::Emoji) {
		return fail("custom emoji fixture is not a Premium emoji document");
	}
	const auto recipientUser
		= sender->session().data().processUsers(MTP_vector<MTPUser>({
			RegressionUser(kRecipientId, false, u"2"_q),
		}));
	if (!recipientUser) {
		return fail("sender did not load the recipient user");
	}

	controller->showPeerHistory(not_null<PeerData *>(recipientUser));
	QCoreApplication::processEvents();
	const auto historyWidget
		= controller->content()->historyWidgetForRegressionTest();
	if (!historyWidget || !historyWidget->history()) {
		return fail("sender message composer was not created");
	}
	controller->tabbedSelector()->chooseCustomEmojiForRegressionTest(
		ChatHelpers::FileChosen{.document = emoji});
	QCoreApplication::processEvents();
	const auto draft = historyWidget->draftWithTagsForRegressionTest();
	if (draft.text != u"🧪"_q || draft.tags.empty()) {
		return fail(
			"custom emoji selector action did not insert a tagged emoji");
	}
	const auto sendHistory = historyWidget->history();
	historyWidget->sendForRegressionTest({});
	const auto sent = sendHistory->lastMessage();
	if (!sent || sent->originalText().text != u"🧪"_q) {
		return fail("message composer did not send the inserted custom emoji");
	}
	std::fprintf(stderr, "Custom emoji UI smoke: custom emoji message sent.\n");

	const auto reactionMessage = sender->session().data().addNewMessage(
		RegressionCustomEmojiMessage(724104, kRecipientId,
									 peerFromUser(kRecipientId), kDocumentId),
		MessageFlags(), NewMessageType::Existing);
	const auto reaction = Data::ReactionId{{kDocumentId}};
	if (!reactionMessage || !reactionMessage->canReact()) {
		return fail("custom reaction fixture cannot be toggled");
	}
	historyWidget->chooseReactionForRegressionTest(reactionMessage->fullId(),
												   reaction);
	QCoreApplication::processEvents();
	if (!ranges::contains(reactionMessage->chosenReactions(), reaction)) {
		return fail("custom reaction action did not toggle the reaction");
	}
	std::fprintf(stderr, "Custom emoji UI smoke: custom reaction toggled.\n");

	const auto statusId = EmojiStatusId{.documentId = kDocumentId};
	primary->widget()->showMainMenu();
	QCoreApplication::processEvents();
	const auto menu = Test::FindFirst<Window::MainMenu>(
		not_null<QWidget *>(primary->widget()));
	if (!menu || !menu->emojiStatusEntryVisibleForRegressionTest()
		|| !menu->openEmojiStatusPickerForRegressionTest()) {
		return fail("custom-server status entry did not open its picker");
	}
	menu->chooseCustomEmojiStatusForRegressionTest(
		not_null<DocumentData *>(emoji));
	QCoreApplication::processEvents();
	if (sender->session().user()->emojiStatusId() != statusId) {
		return fail("status picker action did not persist the selected status");
	}
	std::fprintf(stderr, "Custom emoji UI smoke: status selected.\n");

	const auto remoteSender = recipient->session().data().processUsers(
		MTP_vector<MTPUser>({RegressionUser(kSenderId, false, u"1"_q)}));
	const auto remoteEmoji = recipient->session().data().processDocument(
		RegressionCustomEmojiDocument(static_cast<int64>(kDocumentId)));
	const auto received = recipient->session().data().addNewMessage(
		RegressionCustomEmojiMessage(724105, kSenderId, peerFromUser(kSenderId),
									 kDocumentId),
		MessageFlags(), NewMessageType::Existing);
	if (!remoteSender || !remoteEmoji || !received
		|| received->originalText().entities.empty()) {
		return fail("recipient message did not retain the custom emoji entity");
	}
	recipient->session().api().updates().applyUpdateNoPtsCheck(
		MTP_updateUserEmojiStatus(
			MTP_long(kSenderId.bare),
			MTP_emojiStatus(MTP_flags(0),
							MTP_long(static_cast<int64>(kDocumentId)),
							MTP_int(0))));
	auto badgeParent = QWidget(primary->widget()->bodyWidget());
	auto badge = Info::Profile::Badge(
		&badgeParent, st::settingsInfoPeerBadge, &recipient->session(),
		Info::Profile::BadgeContentForPeer(not_null<PeerData *>(remoteSender)),
		nullptr, [] { return false; });
	QCoreApplication::processEvents();
	if (remoteSender->emojiStatusId() != statusId || !badge.widget()) {
		return fail("recipient did not render the received emoji status");
	}

	std::fprintf(stderr, "Custom emoji UI smoke: PASS (message send, reaction "
						 "toggle, status picker, recipient rendering).\n");
	done(0);
}

void RunAccountLifecycleRegression(Fn<void(int)> done) {
	if (const auto result = StartAccountLifecycleRegression(done)) {
		done(result);
	}
}

} // namespace Tests
