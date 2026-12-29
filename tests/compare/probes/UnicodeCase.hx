class UnicodeCase { static function main() {
	var rs = [new EReg("^\\w$",""), new EReg("^\\d$",""), new EReg("^\\s$",""), new EReg("^[[:alpha:]]$",""), new EReg("^[[:upper:]]$",""), new EReg("^[[:lower:]]$",""), new EReg("^[[:punct:]]$",""), new EReg("^[[:space:]]$",""), new EReg("^[[:alnum:]]$",""), new EReg("^[[:digit:]]$",""), new EReg("^\\h$",""), new EReg("^\\v$",""), new EReg("^\\R$",""), new EReg("^[[:cntrl:]]$",""), new EReg("^[[:print:]]$",""), new EReg("^[[:graph:]]$",""), new EReg("^[[:blank:]]$",""), new EReg("^.$","")];
	var last = "", from = 0;
	for (c in 0...0x30000) {
		if (c >= 0xd800 && c < 0xe000) continue;
		var s = String.fromCharCode(c);
		var k = "";
		for (r in rs) k += r.match(s) ? "1" : "0";
		if (k != last) { if (last != "") Sys.println("C " + from + " " + (c - 1) + " " + last); last = k; from = c; }
		var u = s.toUpperCase(), l = s.toLowerCase();
		if (u != s) Sys.println("U " + c + " " + [for (x in 0...u.length) u.charCodeAt(x)].join(","));
		if (l != s) Sys.println("L " + c + " " + [for (x in 0...l.length) l.charCodeAt(x)].join(","));
	}
	Sys.println("C " + from + " " + 0x2ffff + " " + last);
} }
