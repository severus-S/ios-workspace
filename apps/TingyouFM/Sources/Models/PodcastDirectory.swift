import Foundation

/// Reads only chapter metadata. Playback still goes through the normal play authorization.
final class PodcastDirectory: NSObject, XMLParserDelegate {
    private var elements: [String] = []
    private var text = ""
    private var title = ""
    private var link = ""
    private var date: Date?
    private var entries: [(Int64, String, Date)] = []
    private var seen = Set<Int64>()
    private var isFeed = false
    private let dates: DateFormatter = {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "EEE, dd MMM yyyy HH:mm:ss Z"
        return formatter
    }()

    struct InvalidFeed: LocalizedError {
        var errorDescription: String? { "喜马拉雅的公开订阅未提供可识别的章节目录。" }
    }

    static func chapters(from bytes: Data) throws -> [Chapter] {
        let reader = PodcastDirectory()
        let parser = XMLParser(data: bytes)
        parser.shouldResolveExternalEntities = false
        parser.delegate = reader
        guard parser.parse(), reader.isFeed, !reader.entries.isEmpty else { throw InvalidFeed() }
        return reader.entries.sorted { $0.2 < $1.2 }.enumerated().map { offset, entry in
            Chapter(id: entry.0, index: offset + 1, title: entry.1, duration: nil, creatorType: nil, creatorId: nil)
        }
    }

    func parser(_ parser: XMLParser, didStartElement elementName: String, namespaceURI: String?,
                qualifiedName qName: String?, attributes attributeDict: [String: String] = [:]) {
        elements.append(elementName)
        text = ""
        if elements == ["rss", "channel"] { isFeed = true }
        if elements == ["rss", "channel", "item"] { title = ""; link = ""; date = nil }
    }

    func parser(_ parser: XMLParser, foundCharacters string: String) { text += string }
    func parser(_ parser: XMLParser, foundCDATA block: Data) { text += String(decoding: block, as: UTF8.self) }

    func parser(_ parser: XMLParser, didEndElement elementName: String, namespaceURI: String?, qualifiedName qName: String?) {
        defer { elements.removeLast(); text = "" }
        if elements.count == 4 && elements[2] == "item" {
            let value = text.trimmingCharacters(in: .whitespacesAndNewlines)
            switch elementName {
            case "title": title = value
            case "link": link = value
            case "pubDate": date = dates.date(from: value)
            default: break
            }
        } else if elements == ["rss", "channel", "item"] {
            guard let url = URL(string: link), url.host == "www.ximalaya.com",
                  url.deletingLastPathComponent().path == "/sound", let id = Int64(url.lastPathComponent),
                  !title.isEmpty, let date else { parser.abortParsing(); return }
            if seen.insert(id).inserted { entries.append((id, title, date)) }
        }
    }
}
