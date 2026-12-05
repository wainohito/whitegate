// WhiteGate's mark (macos/icon/make-icon.swift) for the menu bar: the
// shield with W over G, in one colour as menu bar icons are (a template
// image: macOS colours it). Recording: the shield filled, the letters cut
// out of it. The service off: the shield's outline only.
import AppKit

enum Mark {
	/// The shield, in the icon's 1024 square.
	static func shield() -> CGPath {
		let p = CGMutablePath()
		p.move(to: CGPoint(x: 512, y: 872))
		p.addQuadCurve(to: CGPoint(x: 790, y: 790), control: CGPoint(x: 660, y: 872))
		p.addLine(to: CGPoint(x: 790, y: 560))
		p.addCurve(to: CGPoint(x: 512, y: 140), control1: CGPoint(x: 790, y: 320), control2: CGPoint(x: 650, y: 200))
		p.addCurve(to: CGPoint(x: 234, y: 560), control1: CGPoint(x: 374, y: 200), control2: CGPoint(x: 234, y: 320))
		p.addLine(to: CGPoint(x: 234, y: 790))
		p.addQuadCurve(to: CGPoint(x: 512, y: 872), control: CGPoint(x: 364, y: 872))
		p.closeSubpath()
		return p
	}

	/// W over G, as in the icon.
	static func letters(_ c: CGContext) {
		c.setLineWidth(66)
		c.setLineCap(.butt)
		c.setLineJoin(.miter)
		c.setMiterLimit(4)
		c.move(to: CGPoint(x: 398, y: 766))
		c.addLine(to: CGPoint(x: 440, y: 572))
		c.addLine(to: CGPoint(x: 512, y: 714))
		c.addLine(to: CGPoint(x: 584, y: 572))
		c.addLine(to: CGPoint(x: 626, y: 766))
		c.strokePath()
		let center = CGPoint(x: 512, y: 416), r: CGFloat = 96
		c.addArc(center: center, radius: r, startAngle: 38 * .pi / 180, endAngle: 0, clockwise: false)
		c.strokePath()
		c.fill(CGRect(x: 520, y: center.y - 6, width: r + 33 - 8, height: 58))
	}

	static var cache: [Bool: NSImage] = [:]

	static func menuBar(on: Bool) -> NSImage {
		if let i = cache[on] { return i }
		let img = NSImage(size: NSSize(width: 18, height: 18), flipped: false) { rect in
			guard let c = NSGraphicsContext.current?.cgContext else { return false }
			// The shield 16 high, in the middle.
			let k = 16.0 / 732.0
			c.translateBy(x: rect.midX, y: 1)
			c.scaleBy(x: k, y: k)
			c.translateBy(x: -512, y: -140)
			c.setFillColor(NSColor.black.cgColor)
			c.setStrokeColor(NSColor.black.cgColor)
			if on {
				c.addPath(shield())
				c.fillPath()
				c.setBlendMode(.clear)
				letters(c)
			} else {
				c.addPath(shield())
				c.setLineWidth(1.3 / k)
				c.strokePath()
				letters(c)
			}
			return true
		}
		img.isTemplate = true
		img.accessibilityDescription = "WhiteGate Lite"
		cache[on] = img
		return img
	}
}
