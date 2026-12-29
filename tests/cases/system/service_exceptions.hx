import haxe.macro.Context;
class Main {
	static macro function f() {
		var out:Array<String> = [];
		inline function t(n:String, g:Void->Dynamic)
			out.push(n + " " + try Std.string(g()) catch (e:haxe.macro.Expr.Error) "E:" + e.message catch (e:Dynamic) "D:" + e);
		var p = Context.currentPos();
		t("type", () -> Context.getType("nope.Nope"));
		t("sub type", () -> Context.getType("Main.X"));
		t("no name", () -> Context.getType(""));
		t("module", () -> Context.getModule("Nope"));
		t("path", () -> Context.resolvePath("nope.txt"));
		t("unify", () -> Context.unify(Context.getType("Int"), null));
		t("follow", () -> Context.follow(null));
		t("infos", () -> Context.getPosInfos(null));
		t("empty", () -> Context.parse("", p));
		t("placed", () -> Context.parse("a.b", p));
		t("inside", () -> Context.parseInlineString("a", p));
		t("nowhere", () -> Context.parse("1", null));
		t("type here", () -> Context.resolveType(macro :Int, null));
		t("expr", () -> Context.typeof(null));
		t("class", () -> Context.makeExpr(Main, p));
		t("object", () -> Context.makeExpr({a: 1}, p));
		t("structure", () -> Context.typeof(macro {a: 1}));
		t("arguments", () -> Context.getCallArguments());
		return macro $v{out};
	}
	static function main() for (s in (f() : Array<String>)) trace(s);
}
