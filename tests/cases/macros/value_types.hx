import haxe.macro.Context;
import haxe.macro.Type;
using haxe.macro.Tools;
enum En { A; }
class Cl { public static var s = 1; public function new() {} }
abstract Ab(Int) { public static var z = 1; }
enum abstract Ea(Int) { var Q = 1; }
class Main {
	static macro function look(e) {
		function show(t:Type, d = 0):String return switch t {
			case TType(r, p): var x = r.get(); "TType(" + r + " name=" + x.name + " pack=" + x.pack + " module=" + x.module + " priv=" + x.isPrivate + " ext=" + x.isExtern + " meta=" + [for (m in x.meta.get()) m.name] + " doc=" + x.doc + " params=" + p.length + "/" + x.params.length + ")" + (d < 3 ? " -> " + show(x.type, d + 1) : "");
			case TAnonymous(a): var st = switch a.get().status { case AClassStatics(c): "AClassStatics " + c; case AEnumStatics(c): "AEnumStatics " + c; case AAbstractStatics(c): "AAbstractStatics " + c; case x: "" + x; }; "TAnon " + a + " " + st + [for (f in a.get().fields) f.name];
			case t: "" + t;
		}
		var t = Context.typeExpr(e);
		var out = show(t.t) + " | " + t.t.toString() + " | " + show(Context.follow(t.t)) + " | " + Context.typeof(e).toString() + " | " + (try t.t.toComplexType().toString() catch (e:Dynamic) "E " + e);
		Sys.println(out);
		return macro null;
	}
	static function id<T>(x:T):T return x;
	static macro function sub(e) { switch Context.typeExpr(e).expr { case TField(o, _): Sys.println("host " + o.t + " " + o.t.toString()); case TCall(f, a): Sys.println("call " + f.t.toString() + " " + a[0].t.toString()); case x: Sys.println("" + x); } return macro null; }
	static function main() { look(Cl); look(En); look(Ab); look(Ea); look(Main); look(haxe.ds.StringMap); look(String); look(id(Cl)); look([Cl]); var c = Cl; look(c); look({x: Cl}); sub(Cl.s); sub(En.A); sub(Ab.z); sub(id(Cl)); sub(id(En)); sub(Math.PI); }
}
