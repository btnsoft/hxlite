class Main {
	static function main() {
		var n:Int = M.id(2);
		trace(M.id("a"), M.text(1), M.half(), n);
		var l = M.list();
		l.push("x");
		trace(l, M.logic());
	}
}
