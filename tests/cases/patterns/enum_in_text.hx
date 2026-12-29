enum S { R(a:Int); D; }
class Main {
	static function text():String return "q";
	static function main() {
		trace("a" + R(1), R(1) + "a", D + "a", text() + R(2), R(3) + text());
		var s = "q";
		s += R(2);
		trace(s, ("m" : String) + R(2));
		var x = null;
		trace(x ?? R(4));
		x ??= R(5);
		trace(x);
	}
}
