import Foundation

struct PlaybackSegments {
    let intro: Double
    let outroStart: Double?

    init(duration: Double, intro: Int, outro: Int) {
        // Keep at least the middle half of very short chapters.
        let limit = duration.isFinite ? max(0, duration / 4) : 0
        self.intro = min(Double(max(0, intro)), limit)
        let tail = min(Double(max(0, outro)), limit)
        self.outroStart = tail >= 1 ? duration - tail : nil
    }
}
