import haxe.macro.Context;
import haxe.macro.Expr;
class Main {
	static macro function embed() {
		for (n in ["m", "zeta", "a", "file.txt", "b", "Q", "k/x"]) Context.addResource(n, haxe.io.Bytes.ofString("<" + n + ">"));
		return macro null;
	}
	static macro function same(a:Expr, b:Expr) {
		var x = Context.signature({k: [1, 2], t: Context.typeof(a)}), y = Context.signature({k: [1, 2], t: Context.typeof(b)});
		return macro $v{x == y};
	}
	static macro function place(e:Expr) {
		var i = Context.getPosInfos(e.pos);
		return macro $v{(i.max - i.min) + ":" + haxe.macro.PositionTools.toLocation(e.pos).range.start.character};
	}
	static function main() {
		embed();
		Sys.println(haxe.Resource.listNames());
		Sys.println(haxe.Resource.getString("k/x") + haxe.Resource.getBytes("a").length + haxe.Resource.getString("none"));
		Sys.println(same(1, 2) + " " + same(1, "2") + " " + same([1], [2]));
		var s = "éé"; Sys.println(place("ağaç") + s);
	}
}
