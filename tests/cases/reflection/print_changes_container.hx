class P {
	var a:Array<Dynamic>;
	public function new(a) this.a = a;
	public function toString() { a.resize(0); for (i in 0...400000) [i]; return "P"; }
}
class Main {
	static function main() {
		var outer:Array<Dynamic> = [];
		outer.push(([new P(outer), 1, 2, 3] : Array<Dynamic>));
		trace(Std.string(outer));
	}
}
