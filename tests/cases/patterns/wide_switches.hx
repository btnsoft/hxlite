enum Op { A; B(n:Int); C(s:String); D; E(x:Int, y:Int); F; G(o:Op); H; I; J; K(f:Float); L; }
enum abstract Key(String) { var Up = "up"; var Down = "down"; var Left = "left"; var Right = "right"; var Fire = "fire"; var Jump = "jump"; }
class Main {
	static var seen = [];
	static function dense(n:Null<Int>) return switch n {
		case 0: "zero"; case 1 | 2: "low"; case 3: "three"; case 4: "four"; case 5: "five"; case 6 if (seen.length > 3): "six late";
		case 7: "seven"; case 8: "eight"; case 9: "nine"; case 10: "ten"; case 6: "six"; case -3: "minus"; case x: "other " + x;
	}
	static function sparse(n:Int) return switch n {
		case 0: 1; case 1000000: 2; case -2147483648: 3; case 2147483647: 4; case 77: 5; case 78: 6; case 79: 7; case 80: 8; case 81: 9; case 82: 10; case _: 0;
	}
	static function far(n:Int) return switch n {
		case 32760: "a"; case 32761: "b"; case 32762: "c"; case 32763: "d"; case 32764: "e"; case 32765: "f"; case 32766: "g"; case 32767: "h"; case 32768: "i"; case 32769: "j"; case 32770: "k"; case _: "-";
	}
	static function word(s:String) return switch s {
		case "": "empty"; case "a": "1"; case "b" | "c": "2"; case "é": "accent"; case "dup": "dup"; case null: "null"; case "long" if (seen.length == 0): "guarded";
		case "0123456789012345678901234567890123456789012345678901234567890123456789": "very long"; case "after": "after"; case "end": "end"; case t: "<" + t + ">";
	}
	static function tree(o:Op):String return switch o {
		case A: "a"; case B(0): "b0"; case B(n) if (n > 5): "b big " + n; case B(n): "b " + n; case C("x" | "y"): "c xy"; case C(s): "c " + s;
		case D: "d"; case E(x, y): "e " + (x + y); case F: "f"; case G(A): "g a"; case G(o): "g(" + tree(o) + ")"; case H: "h"; case I | J: "ij"; case K(f): "k " + f; case L: "l";
	}
	static function key(k:Key) return switch k { case Up: 1; case Down: 2; case Left: 3; case Right: 4; case Fire: 5; case Jump: 6; }
	static function pair(a:Int, s:String) return switch [a, s] {
		case [1, "x"]: 1; case [2, "x"]: 2; case [3, _]: 3; case [4, "y"]: 4; case [5, "y"]: 5; case [6, _]: 6; case [7, _]: 7; case [8, "z"]: 8; case [9, _]: 9; case [10, _]: 10; case [_, "x"]: 11; case _: 12;
	}
	static function loose(d:Dynamic) return switch d {
		case 1: "i1"; case 2: "i2"; case 3: "i3"; case 4: "i4"; case 5: "i5"; case 6: "i6"; case 7: "i7"; case 8: "i8"; case 9: "i9"; case 10: "i10"; case 11: "i11"; case _: "none";
	}
	static function counted(n:Int) {
		var log = [];
		for (i in 0...n) {
			switch i {
				case 0: continue; case 1: log.push("one"); case 2: log.push("two"); case 3: case 4: log.push("four"); case 5: log.push("five");
				case 6: log.push("six"); case 7: log.push("seven"); case 8: log.push("eight"); case 9: log.push("nine"); case 10: break; case _: log.push("?");
			}
			log.push("" + i);
		}
		return log.join(" ");
	}
	static function captured(o:Op) {
		var f = switch o { case A: () -> 0; case B(n): () -> n++; case C(s): () -> s.length; case D: () -> 1; case E(x, y): () -> x * y; case F: () -> 2; case G(_): () -> 3; case H: () -> 4; case I: () -> 5; case J: () -> 6; case K(z): () -> Std.int(z); case L: () -> 7; };
		return f() * 100 + f();
	}
	static function main() {
		for (i in [null, -4, -3, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 100000]) trace(dense(i));
		seen = [for (i in 0...5) i];
		trace(dense(6));
		seen = [];
		for (i in [0, 1000000, -2147483648, 2147483647, 77, 82, 83, -1]) trace(sparse(i));
		for (i in [-32776, 32759, 32760, 32767, 32768, 32770, 32771]) trace(far(i));
		for (s in ["", "a", "b", "c", "é", "dup", null, "long", "0123456789012345678901234567890123456789012345678901234567890123456789", "after", "end", "zz", "A"]) trace(word(s));
		seen.push(1);
		trace(word("lo" + "ng"));
		var all = [A, B(0), B(3), B(9), C("x"), C("y"), C("q"), D, E(1, 2), F, G(A), G(G(B(1))), H, I, J, K(1.5), L];
		for (o in all) trace(tree(o), captured(o));
		for (k in [Up, Down, Left, Right, Fire, Jump]) trace(key(k));
		for (a in 0...12) trace(pair(a, "x"), pair(a, "y"), pair(a, "z"));
		for (d in ([1, 2.0, 3.5, "4", null, 11, 12, true, A] : Array<Dynamic>)) trace(loose(d));
		trace(counted(5), counted(20));
		try trace(tree(null)) catch (e:Dynamic) trace("null enum");
	}
}
