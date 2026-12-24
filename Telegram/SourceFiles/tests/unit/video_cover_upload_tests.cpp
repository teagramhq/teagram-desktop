/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tests/unit/unit_test.h"

#include "base/flat_map.h"
#include "data/data_msg_id.h"
#include "storage/file_upload.h"
#include "storage/video_cover_upload.h"

TEST_CASE(FailedVideoCoverNotifiesParentAndClearsState) {
	const auto videoId = FullMsgId(PeerId(1), 1);
	const auto coverId = FullMsgId(PeerId(1), 2);
	auto waitingCover = base::flat_map<FullMsgId, Storage::UploadedMedia>();
	waitingCover.emplace(coverId, Storage::UploadedMedia{
									  .fullId = videoId,
								  });
	auto videoIdToCoverId = base::flat_map<FullMsgId, FullMsgId>();
	videoIdToCoverId.emplace(videoId, coverId);

	auto failedVideoId = FullMsgId();
	auto failedCount = 0;
	Storage::details::FailVideoCover(coverId, waitingCover, videoIdToCoverId,
									 [&](const Storage::UploadedMedia &video) {
										 failedVideoId = video.fullId;
										 ++failedCount;
									 });

	CHECK(failedCount == 1);
	CHECK(failedVideoId == videoId);
	CHECK(waitingCover.empty());
	CHECK(videoIdToCoverId.empty());
}

TEST_CASE(FailedVideoCoverUploadMarksParentMessageFailed) {
	const auto videoId = FullMsgId(PeerId(1), 1);
	const auto coverId = FullMsgId(PeerId(1), 2);
	auto waitingCover = base::flat_map<FullMsgId, Storage::UploadedMedia>();
	waitingCover.emplace(coverId, Storage::UploadedMedia{
									  .fullId = videoId,
								  });
	auto videoIdToCoverId = base::flat_map<FullMsgId, FullMsgId>();
	videoIdToCoverId.emplace(videoId, coverId);

	auto failedVideoId = FullMsgId();
	auto receivedMarkMessageFailed = false;
	auto failCoverUploadCount = 0;
	Storage::details::FailVideoCoverUpload(
		coverId, true, waitingCover, videoIdToCoverId,
		[&](FullMsgId failedCoverId, bool markMessageFailed) {
			receivedMarkMessageFailed = markMessageFailed;
			Storage::details::FailVideoCover(
				failedCoverId, waitingCover, videoIdToCoverId,
				[&](const Storage::UploadedMedia &video) {
					failedVideoId = video.fullId;
				});
		},
		[&](FullMsgId, bool) { ++failCoverUploadCount; });

	CHECK(failedVideoId == videoId);
	CHECK(receivedMarkMessageFailed);
	CHECK(failCoverUploadCount == 0);
	CHECK(waitingCover.empty());
	CHECK(videoIdToCoverId.empty());
}

TEST_CASE(FailedVideoUploadFailsCoverAndPropagatesMessageFailure) {
	const auto videoId = FullMsgId(PeerId(1), 1);
	const auto coverId = FullMsgId(PeerId(1), 2);
	auto waitingCover = base::flat_map<FullMsgId, Storage::UploadedMedia>();
	waitingCover.emplace(coverId, Storage::UploadedMedia{
									  .fullId = videoId,
								  });
	auto videoIdToCoverId = base::flat_map<FullMsgId, FullMsgId>();
	videoIdToCoverId.emplace(videoId, coverId);

	auto failedVideoId = FullMsgId();
	auto receivedMarkMessageFailed = false;
	auto failedCoverId = FullMsgId();
	auto failedCoverMarkMessageFailed = false;
	Storage::details::FailVideoCoverUpload(
		videoId, true, waitingCover, videoIdToCoverId,
		[&](FullMsgId failedCover, bool markMessageFailed) {
			receivedMarkMessageFailed = markMessageFailed;
			Storage::details::FailVideoCover(
				failedCover, waitingCover, videoIdToCoverId,
				[&](const Storage::UploadedMedia &video) {
					failedVideoId = video.fullId;
				});
		},
		[&](FullMsgId failedCover, bool markMessageFailed) {
			failedCoverId = failedCover;
			failedCoverMarkMessageFailed = markMessageFailed;
		});

	CHECK(failedVideoId == videoId);
	CHECK(receivedMarkMessageFailed);
	CHECK(failedCoverId == coverId);
	CHECK(failedCoverMarkMessageFailed);
	CHECK(waitingCover.empty());
	CHECK(videoIdToCoverId.empty());
}
