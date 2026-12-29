class UnicodeScripts { static function main() {
	var a = Sys.args(), r = [for (x in a) new EReg("^\\p{" + x + "}$", "")];
	var from = [for (x in a) -1];
	for (c in 0...0x110001) {
		if (c >= 0xd800 && c < 0xe000) continue;
		var s = c == 0x110000 ? "" : String.fromCharCode(c);
		for (i in 0...r.length) {
			var m = c < 0x110000 && r[i].match(s);
			if (m && from[i] < 0) from[i] = c;
			else if (!m && from[i] >= 0) { Sys.println(a[i] + " " + from[i] + " " + (c - 1)); from[i] = -1; }
		}
	}
} }
