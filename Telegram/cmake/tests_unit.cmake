# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

# A console test binary for the parts of the client that can be checked
# without a display or a server. It links the same td_mtproto objects the
# application does, so the code under test is the shipped code, and it
# adds only its own few translation units to the build.
#
# Kept apart from cmake/tests.cmake: that one builds test_text, a windowed
# app a human looks at, and is off by default. This one has to run
# unattended in CI, so it is always built.

add_executable(test_unit)
init_target(test_unit "(tests)")

if(UNIX)
    add_library(test_unit_system_resolver SHARED
        ${src_loc}/tests/unit/system_resolver_fixture.c
    )
    target_compile_features(test_unit_system_resolver PRIVATE c_std_11)
    target_include_directories(test_unit_system_resolver PRIVATE ${src_loc})
    target_link_libraries(test_unit_system_resolver PRIVATE ${CMAKE_DL_LIBS})
    target_link_libraries(test_unit PRIVATE test_unit_system_resolver)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(desktop_scale_check_fs_counter SHARED
        ${src_loc}/tests/desktop_scale_check_fs_counter.c
    )
    target_compile_features(desktop_scale_check_fs_counter PRIVATE c_std_11)
    target_link_libraries(desktop_scale_check_fs_counter PRIVATE ${CMAKE_DL_LIBS})
    set_target_properties(desktop_scale_check_fs_counter PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    )
endif()

if(APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set_property(TARGET test_unit PROPERTY ENABLE_EXPORTS ON)
    target_compile_options(test_unit PRIVATE -fno-omit-frame-pointer)
    nice_target_sources(test_unit ${src_loc}
    PRIVATE
        core/ui_stall_watchdog.cpp
        core/ui_stall_log_writer.cpp
        core/ui_stall_log_writer.h
        tests/unit/ui_stall_watchdog_tests.cpp
    )
endif()

target_include_directories(test_unit PRIVATE ${src_loc})
target_include_directories(test_unit PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen)
add_dependencies(test_unit td_lang)
find_package(Python3 REQUIRED)
file(TO_CMAKE_PATH "${Python3_EXECUTABLE}" teagram_test_python_executable)
file(TO_CMAKE_PATH
    "${CMAKE_SOURCE_DIR}/Telegram/build/teagram_update_manifest.py"
    teagram_test_update_manifest_script)
target_compile_definitions(test_unit PRIVATE
    TDESKTOP_UNIT_TESTS
    TDESKTOP_API_ID=${TDESKTOP_API_ID}
    TDESKTOP_API_HASH=${TDESKTOP_API_HASH}
    "TDESKTOP_TEST_PYTHON_EXECUTABLE=\"${teagram_test_python_executable}\""
    "TDESKTOP_TEST_TEAGRAM_UPDATE_PRODUCER=\"${teagram_test_update_manifest_script}\""
    "TDESKTOP_TEST_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\""
)

# Xcode links every object from an object-library dependency into each
# consumer. Keep the test executable's link selective: some mtproto objects
# refer to application-only implementations that are deliberately absent
# from this console harness.
add_library(test_unit_mtproto STATIC
    $<TARGET_OBJECTS:td_mtproto>
)
init_target(test_unit_mtproto "(tests)")
target_include_directories(test_unit_mtproto PRIVATE ${src_loc})
nice_target_sources(test_unit_mtproto ${src_loc}
PRIVATE
    tests/unit/logs_stub.cpp
)
target_link_libraries(test_unit_mtproto
PRIVATE
    desktop-app::lib_base
    desktop-app::external_zlib
)

# The production storage sources are written expecting the application's
# prelude, while the mtproto headers additionally need their own network
# prelude. Reuse both instead of changing production includes for this test.
target_precompile_headers(test_unit PRIVATE
    ${src_loc}/stdafx.h
    ${src_loc}/mtproto/mtproto_pch.h
)

nice_target_sources(test_unit ${src_loc}
PRIVATE
    core/shutdown_loop.cpp
    core/single_instance_lock.cpp
    core/single_instance_lock.h
    core/teagram_icon_choice.cpp
    core/url_scheme_policy.cpp
    core/teagram_update_verification.cpp
    core/teagram_update_state.cpp
    core/teagram_update_download.cpp
    core/local_url_conversion.cpp
    core/fragment_link_v1.cpp
    core/sticker_import.cpp
    core/telegram_sticker_import.cpp
    api/api_telegram_sticker_pack.cpp
    api/api_sticker_set_import_requests.cpp
    boxes/sticker_import_feedback.cpp
    # Compiled in the application target only, so the test links it
    # directly: the code under test is the shipped code.
    passport/passport_encryption.cpp
    core/hash_sha.cpp
    core/hash_md5.cpp
    core/mac_protected_path_policy.cpp
    core/file_location.cpp
    media/clip/media_clip_check_streaming.cpp
    data/data_peer_id.cpp
    data/data_pts_waiter.cpp
    intro/intro_server_discovery.cpp
    intro/intro_signup_error.cpp
    intro/intro_signup_invite_validation.cpp
    intro/intro_signup_terms.cpp
    intro/intro_turnstile.cpp
    intro/intro_username_validation.cpp
    mtproto/connection_http.cpp
    # This app-only path is exercised by the WEB proxy socket regression test.
    mtproto/connection_tcp.cpp
    mtproto/details/mtproto_web_proxy_socket.cpp
    mtproto/web_proxy/web_proxy_frame.cpp
    mtproto/web_proxy/web_proxy_transport.cpp
    mtproto/web_proxy/web_proxy_webview.cpp
    tests/unit/web_proxy_app_stubs.cpp
    settings/sections/settings_invite_state.cpp
    main/main_account_persistence.cpp
    storage/details/storage_file_utilities.cpp
    storage/serialize_common.cpp
    storage/storage_account_persistence.cpp
    storage/storage_server_forget_startup.cpp
    storage/storage_domain.cpp
    tests/unit/main_domain_schedule_write_accounts_stub.cpp
    tests/unit/crl_on_main_update_requests_stub.cpp
    tests/unit/api_compose_with_ai_tests.cpp
    tests/unit/bio_save_failure_tests.cpp
    tests/unit/data_chat_participants_tests.cpp
    tests/unit/data_custom_emoji_tests.cpp
    tests/unit/data_download_manager_tests.cpp
    tests/unit/data_document_download_policy_tests.cpp
    tests/unit/data_message_reactions_tests.cpp
    tests/unit/dialogs_list_order_tests.cpp
    tests/unit/debug_mode_tests.cpp
    tests/unit/edit_admin_rights_save_tests.cpp
    tests/unit/edit_peer_permissions_save_tests.cpp
    tests/unit/emoji_background_tasks_tests.cpp
    tests/unit/emoji_status_promo_tests.cpp
    tests/unit/export_output_string_tests.cpp
    tests/unit/ffmpeg_frame_generator_tests.cpp
    tests/unit/file_download_image_buffer_tests.cpp
    tests/unit/ffmpeg_frame_storage_tests.cpp
    tests/unit/intro_signup_error_tests.cpp
    tests/unit/intro_signup_invite_validation_tests.cpp
    tests/unit/intro_signup_terms_tests.cpp
    tests/unit/intro_server_submit_tests.cpp
    tests/unit/intro_turnstile_tests.cpp
    tests/unit/intro_username_validation_tests.cpp
    tests/unit/local_url_conversion_tests.cpp
    tests/unit/main_domain_policy_tests.cpp
    tests/unit/storage_startup_selector_tests.cpp
    tests/unit/fragment_link_v1_tests.cpp
    tests/unit/media_clip_check_streaming_tests.cpp
    tests/unit/sticker_import_tests.cpp
    tests/unit/url_scheme_policy_tests.cpp
    tests/unit/mac_menu_text_tests.cpp
    tests/unit/mac_protected_path_policy_tests.cpp
    tests/unit/mtproto_custom_server_input_tests.cpp
    tests/unit/mtproto_dc_options_tests.cpp
    tests/unit/mtproto_web_proxy_socket_tests.cpp
    tests/unit/mtproto_dump_to_text_tests.cpp
    tests/unit/mtp_instance_tests.cpp
    core/core_settings_proxy.cpp
    tests/unit/settings_proxy_tests.cpp
    tests/unit/profile_temp_directory_tests.cpp
    mtproto/mtp_instance.h
    tests/unit/passport_credentials_secret_tests.cpp
    tests/unit/persistent_key_rejection_tests.cpp
    tests/unit/server_discovery_tests.cpp
    tests/unit/server_enrollment_tests.cpp
    tests/unit/server_endpoint_refresh_test_support.h
    tests/unit/session_private_tests.cpp
    tests/unit/single_instance_takeover_tests.cpp
    tests/unit/settings_active_sessions_tests.cpp
    tests/unit/settings_invite_state_tests.cpp
    tests/unit/settings_local_passcode_leave_tests.cpp
    tests/unit/settings_privacy_policy_tests.cpp
    tests/unit/storage_domain_restart_support.cpp
    tests/unit/teagram_icon_render_tests.cpp
    tests/unit/teagram_update_verification_tests.cpp
    tests/unit/upload_limits_tests.cpp
    tests/unit/update_policy_tests.cpp
    tests/unit/external_control_policy_tests.cpp
    tests/unit/username_check_state_tests.cpp
    tests/unit/video_cover_upload_tests.cpp
    tests/unit/window_saved_windows_tests.cpp
    tests/unit/unit_test.cpp
    tests/unit/unit_test.h
    mtproto/connection_abstract.h
    mtproto/connection_server_resolving.cpp
    mtproto/connection_server_resolving.h
    mtproto/proxy_check.cpp
    mtproto/session_private.cpp
    mtproto/session_private.h
)

if(UNIX)
    nice_target_sources(test_unit ${src_loc}
    PRIVATE
        core/teagram_update_archive.cpp
        core/teagram_update_manager.cpp
        core/teagram_update_manager.h
        core/teagram_update_replacement.cpp
        tests/unit/teagram_update_download_tests.cpp
    )
endif()

nice_target_sources(test_unit ${res_loc}
PRIVATE
    qrc/telegram/mac_icons.qrc
)

if(APPLE)
    set_property(SOURCE ${src_loc}/core/teagram_update_install_mac.mm APPEND
        PROPERTY COMPILE_DEFINITIONS
        TDESKTOP_TEAGRAM
        TDESKTOP_TEAGRAM_UPDATE_BUILD=${TDESKTOP_TEAGRAM_UPDATE_BUILD}ULL
        "TDESKTOP_TEAGRAM_UPDATE_CHANNEL=\"${TDESKTOP_TEAGRAM_UPDATE_CHANNEL}\""
    )
    nice_target_sources(test_unit ${src_loc}
    PRIVATE
        core/teagram_update_install_mac.mm
        core/teagram_update_install.h
        tests/unit/mac_protected_path_runtime_stub.cpp
        tests/unit/mac_file_bookmark_stub.cpp
    )
endif()

target_link_libraries(test_unit
PRIVATE
    ${CMAKE_DL_LIBS}
    test_unit_mtproto
    desktop-app::lib_ffmpeg
    tdesktop::td_scheme
    desktop-app::lib_base
    desktop-app::lib_crl
    desktop-app::lib_storage
    desktop-app::lib_ui
    desktop-app::lib_webview
    desktop-app::lib_tl
    desktop-app::external_kcoreaddons
    desktop-app::external_qt
    desktop-app::external_openssl
    desktop-app::external_zlib
    desktop-app::external_xxhash
)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(test_unit_td_ui STATIC $<TARGET_OBJECTS:td_ui>)
    init_target(test_unit_td_ui "(tests)")
    add_dependencies(test_unit td_ui_styles)

    target_compile_definitions(test_unit PRIVATE
        TDESKTOP_TEAGRAM
        TDESKTOP_TEAGRAM_UPDATE_BUILD=${TDESKTOP_TEAGRAM_UPDATE_BUILD}ULL
        "TDESKTOP_TEAGRAM_UPDATE_CHANNEL=\"${TDESKTOP_TEAGRAM_UPDATE_CHANNEL}\""
    )

    target_compile_options(test_unit PRIVATE -funsigned-char)

    nice_target_sources(test_unit ${src_loc}
    PRIVATE
        platform/linux/app_data_path.cpp
        platform/linux/single_instance_local_server_name.cpp
        tests/unit/emoji_cache_shutdown_tests.cpp
        tests/unit/linux_data_path_tests.cpp
        tests/unit/linux_desktop_identity_tests.cpp
        tests/unit/linux_local_socket_path_tests.cpp
        tests/unit/send_button_tests.cpp
        tests/unit/username_input_tests.cpp
        ui/widgets/fields/username_input.cpp
    )

    nice_target_sources(test_unit ${res_loc}
    PRIVATE
        qrc/telegram/animations.qrc
    )

    target_link_options(test_unit PRIVATE
        "LINKER:--wrap=_ZN6Lottie11ReadContentERK10QByteArrayRK7QString"
    )

    target_link_libraries(test_unit
    PRIVATE
        test_unit_td_ui
        tdesktop::td_lang
        desktop-app::lib_lottie
        desktop-app::external_tlottie
        Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin
    )
    if (QT_VERSION_MAJOR GREATER_EQUAL 6)
        target_link_libraries(test_unit
        PRIVATE
            Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin_init
        )
    endif()

    if (TDESKTOP_API_TEST)
        set_property(SOURCE ${src_loc}/main.cpp APPEND PROPERTY
            COMPILE_DEFINITIONS TDESKTOP_TEST_QPA_OFFSCREEN
        )
        target_link_libraries(Telegram
        PRIVATE
            Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin
        )
        if (QT_VERSION_MAJOR GREATER_EQUAL 6)
            target_link_libraries(Telegram
            PRIVATE
                Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin_init
            )
        endif()
    endif()
endif()

# Put it beside Telegram in out/<config>/ instead of the target's own
# binary dir, so one documented path finds it. The generator appends the
# config, as it does for the application.
set_target_properties(test_unit PROPERTIES
    AUTOMOC ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)

target_prepare_qrc(test_unit)

if(APPLE AND CMAKE_CONFIGURATION_TYPES)
    add_custom_command(TARGET test_unit POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_BINARY_DIR}/test_unit.rcc"
            "$<TARGET_FILE_DIR:test_unit>/test_unit.rcc"
        VERBATIM
    )
endif()
