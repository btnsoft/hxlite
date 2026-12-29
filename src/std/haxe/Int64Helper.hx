package haxe;

class Int64Helper {
	public static function parseString(sParam:String):Int64 {
		var s = StringTools.trim(sParam), neg = s.charAt(0) == "-", r = Int64.ofInt(0), ten = Int64.ofInt(10);
		if (neg) s = s.substr(1);
		for (i in 0...s.length) {
			var d:Int = s.charCodeAt(i) - "0".code;
			if (d < 0 || d > 9) throw "NumberFormatError";
			if (neg) {
				r = r * ten - Int64.ofInt(d);
				if (r > 0) throw "NumberFormatError: Underflow";
			} else {
				r = r * ten + Int64.ofInt(d);
				if (r < 0) throw "NumberFormatError: Overflow";
			}
		}
		return r;
	}
	public static function fromFloat(f:Float):Int64 {
		if (Math.isNaN(f) || !Math.isFinite(f)) throw "Number is NaN or Infinite";
		var whole = f - (f % 1);
		if (whole > 9007199254740991) throw "Conversion overflow";
		if (whole < -9007199254740991) throw "Conversion underflow";
		var r = Int64.ofInt(0), neg = whole < 0, rest = neg ? -whole : whole, i = 0;
		while (rest >= 1) {
			var bit = rest % 2;
			rest = (rest - bit) / 2;
			if (bit >= 1) r = r | Int64.shl(Int64.ofInt(1), i);
			i++;
		}
		return neg ? -r : r;
	}
}
