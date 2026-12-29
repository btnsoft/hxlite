enum abstract F(Int) {
	var A = 1;
	var B = F.A;
	var C = (A);
	var D = or(A, 4);
	static inline function or(a:F, n:Int):F return cast 5;
}
class Main {
	static inline var SAME = "a" == "b";
	static function main() {
		trace(F.B, F.D, SAME);
		trace(switch (F.A) { case C: "c"; case _: "other"; });
	}
}
