import haxe.macro.Context; import haxe.macro.Expr;
enum E { A; B(x:Int, s:String); }
class C<T> { public var v:T; public function new(v:T) this.v = v; public function f(?p:haxe.PosInfos) return p.lineNumber; }
class Main {
  #if macro
  static function dump(v:Dynamic):String {
    if (v == null) return "null";
    if (Std.isOfType(v, String)) return '"' + v + '"';
    if (Std.isOfType(v, Array)) return "[" + [for (x in (v:Array<Dynamic>)) dump(x)].join(", ") + "]";
    switch Type.typeof(v) {
      case TEnum(e): var p = Type.enumParameters(v); return Type.enumConstructor(v) + (p.length == 0 ? "" : "(" + p.map(dump).join(", ") + ")");
      case TObject: var l = Reflect.fields(v); if (l.indexOf("min") >= 0 && l.indexOf("file") >= 0) return "P"; l.sort(Reflect.compare); return "{" + [for (f in l) if (f != "pos") f + ":" + dump(Reflect.field(v, f))].join(", ") + "}";
      case _: return Std.string(v).substr(0, 5) == "#pos(" ? "P" : Std.string(v);
    }
  }
  #end
  macro static function d(e:Expr) return macro $v{dump(Context.getTypedExpr(Context.typeExpr(e)).expr)};
  static var st = 1;
  static function main() {
    trace(d({b: 1, "a": "x"})); trace(d({"a-b": 1})); trace(d('q$st')); trace(d("s")); trace(d(1.50));
    trace(d(function(a:Int, ?b:String, c = 3) return a)); trace(d({ var x = 1, y:String = null; final z = 2; x + z; }));
    trace(d(try { st; } catch (e:String) { 1; })); trace(d(while (st < 0) { break; continue; }));
    trace(d(do st++ while (st < 5))); trace(d(new C<Int>(1).f())); trace(d(cast st)); trace(d(cast(st, Int))); trace(d((st:Float))); trace(d(~/a/g));
    trace(d(if (st > 1) 1)); trace(d(if (st > 1) 1 else 2)); trace(d(throw "x")); trace(d(-st)); trace(d(st++)); trace(d(E.A)); trace(d(st == null));
    trace(d({ function g(a:Int):Int return a; g(2); })); trace(d(a -> a + 1)); trace(d({ return; }));
  }
}
