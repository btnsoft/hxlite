enum abstract Mode(Int) { var Fast = 1; var Slow = 2; }
class Main {
	static inline var K = 7;
	static inline var MODE = Mode.Slow;
	static inline var A = switch MODE { case Fast: "fast"; case Slow: "slow"; }
	static inline var B = switch K { case x if (x > 9): 1; case 6 | 7: K * 2; case _: Std.random(3); }
	static inline var C = switch K { case (_ + 1) => 8: 1.5; case _: 2; }
	static inline var D = { var a = 1; if (K == 7) a = 5; a + 1; }
	static inline var E = 1 + (switch [1, K] { case [2, _]: 0; case [a, b]: a + b; });
	static inline var F = switch 1 { case 2: throw "no"; case _: null; }
	static function which(v:Int) return switch v { case B: "b"; case E: "e"; case _: "none"; }
	static function main() trace(A, B, C, D, E, F, which(14), which(9), which(1));
}
