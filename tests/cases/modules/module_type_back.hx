import haxe.macro.Context; import haxe.macro.Expr; import haxe.macro.Type;
using haxe.macro.Tools;
class G<T, U:String> { public var a:T; public static var st:Int; public function new() {} public function m<X>(x:X):Int return 1; }
enum En<T> { A; B(x:T); }
typedef Td<T> = {a:T, ?b:Int};
abstract Ab<T>(T) from T {}
class Main {
 macro static function run() {
  var out = [];
  function p(s:String) out.push(s);
  for (n in ["Main.G", "Main.En", "Main.Td", "Main.Ab", "String", "Array", "Int"]) {
   var t = Context.getType(n); p(t.toString());
   var m = try t.toModuleType() catch (e) { p("E " + Std.string(e)); continue; }
   p(Std.string(m)); p(m.fromModuleType().toString());
  }
  haxe.macro.CompilationServer.setModuleCheckPolicy(["a"], [NoCheckShadowing], true, MacroContext);
  haxe.macro.CompilationServer.invalidateFiles([]);
  var c = Context.getType("Main.G").getClass();
  p([for (f in c.fields.get()) f.name + ":" + f.type.toString()].join(" ")); p(c.findField("m") == null ? "none" : "m"); p("" + (c.findField("st", true) != null)); p("" + c.findField("zz"));
  p((macro a.b.c).toString()); p(["a", "b"].toFieldExpr().toString()); p(haxe.macro.MacroStringTools.toDotPath(["a"], "B")); p(haxe.macro.MacroStringTools.toDotPath([], "B"));
  return macro $v{out};
 }
 static function main() for (x in (run() : Array<String>)) Sys.println(x);
}
