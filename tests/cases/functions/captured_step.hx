class Main {
	static function main() {
		var v = 7;
		function seen() return v;
		var a:Array<Dynamic> = [++v, [v]];
		trace(a, seen());
	}
}
