import Foundation
import XCTest
@testable import TingyouCore

final class PodcastDirectoryTests: XCTestCase {
    func testReadsPublicFeedInPublicationOrder() throws {
        let xml = """
        <rss><channel>
        <item><title><![CDATA[Chapter 2]]></title><link>https://www.ximalaya.com/sound/22</link><pubDate>Wed, 29 Apr 2020 06:00:08 GMT</pubDate></item>
        <item><title>Chapter 1</title><link>https://www.ximalaya.com/sound/11</link><pubDate>Tue, 28 Apr 2020 06:00:08 GMT</pubDate></item>
        </channel></rss>
        """
        let chapters = try PodcastDirectory.chapters(from: Data(xml.utf8))
        XCTAssertEqual(chapters.map { $0.id }, [11, 22])
        XCTAssertEqual(chapters.map { $0.index }, [1, 2])
        XCTAssertEqual(chapters.last?.title, "Chapter 2")
        XCTAssertThrowsError(try PodcastDirectory.chapters(from: Data("<html/>".utf8)))
    }
}
