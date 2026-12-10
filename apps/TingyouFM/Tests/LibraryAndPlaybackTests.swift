import Foundation
import XCTest
@testable import TingyouCore

final class LibraryAndPlaybackTests: XCTestCase {
    func testIndependentFavoritesMergeAndDeletionWinsAgainstOlderCopies() throws {
        let first = try album(id: 9)
        let second = try album(id: 12)
        let earlier = Date(timeIntervalSince1970: 100)
        let later = Date(timeIntervalSince1970: 200)
        let firstDevice = LibraryCloudSnapshot(favorites: [
            first.id: .init(value: first, updatedAt: earlier)
        ])
        let secondDevice = LibraryCloudSnapshot(favorites: [
            first.id: .init(value: nil, updatedAt: later),
            second.id: .init(value: second, updatedAt: later)
        ])
        let merged = firstDevice.merging(secondDevice)
        XCTAssertEqual(merged, secondDevice.merging(firstDevice))
        XCTAssertNil(merged.favorites[first.id]?.value)
        XCTAssertEqual(merged.favorites[first.id]?.updatedAt, later)
        XCTAssertEqual(merged.favorites[second.id]?.value, second)
        XCTAssertEqual(try JSONDecoder().decode(LibraryCloudSnapshot.self, from: JSONEncoder().encode(merged)), merged)
    }

    func testNewProgressCanReplaceAnOlderHistoryDeletion() throws {
        let record = ListeningEntry(album: try album(id: 7), lastChapterIdx: 3, lastPositionSec: 95,
                                    chapterTitle: "Chapter 3", duration: 210,
                                    updatedAt: Date(timeIntervalSince1970: 300))
        let deleted = LibraryCloudSnapshot(history: [
            record.id: .init(value: nil, updatedAt: Date(timeIntervalSince1970: 200))
        ])
        let newProgress = LibraryCloudSnapshot(history: [
            record.id: .init(value: record, updatedAt: record.updatedAt)
        ])
        XCTAssertEqual(deleted.merging(newProgress).history[record.id]?.value, record)
    }

    func testSegmentLimitsProtectShortAndUnknownChapters() {
        let long = PlaybackSegments(duration: 600, intro: 15, outro: 30)
        XCTAssertEqual(long.intro, 15)
        XCTAssertEqual(long.outroStart, 570)
        let short = PlaybackSegments(duration: 20, intro: 45, outro: 45)
        XCTAssertEqual(short.intro, 5)
        XCTAssertEqual(short.outroStart, 15)
        let unknown = PlaybackSegments(duration: .infinity, intro: 30, outro: 30)
        XCTAssertEqual(unknown.intro, 0)
        XCTAssertNil(unknown.outroStart)
        XCTAssertNil(PlaybackSegments(duration: 600, intro: 0, outro: 0).outroStart)
    }

    private func album(id: Int) throws -> Album {
        try JSONDecoder().decode(Album.self, from: Data("{\"id\":\(id),\"title\":\"Album\"}".utf8))
    }
}
