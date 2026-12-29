import haxe.rtti.*; import haxe.rtti.CType;
@:rtti class R<T> { public var a:Int = 1; /** doc **/ public var p(get, never):Null<String>; function get_p() return null; @m public static function f<X:R<Int>>(x:X, ?y:Float = 1.5):Array<X->Void> return null; private var fn:(a:Int)->{q:Int}; public function new() {} dynamic function d() {} inline function i(z:Dynamic) {} public final fi = 3; }
@:rtti class S extends R<Int> implements J {} interface J {} @:rtti enum E1 { A; B(x:Int, ?y:String); }
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + Std.string(e));
static function main() {
 t("has", () -> [Rtti.hasRtti(R), Rtti.hasRtti(Main)]); t("none", () -> Rtti.getRtti(Main));
 for (c in ([R, S] : Array<Class<Dynamic>>)) t("cls", () -> { var r = Rtti.getRtti(c); r.path + r.params + (r.superClass == null ? "-" : CTypeTools.toString(CClass(r.superClass.path, r.superClass.params))) + r.interfaces.length + "\n" + [for (l in [r.fields, r.statics]) for (f in l) f.name + ":" + CTypeTools.toString(f.type) + " " + f.isPublic + f.isFinal + f.isOverride + f.get + f.set + f.params + f.doc + f.meta + f.expr].join("\n"); });
 t("raw", () -> (untyped R.__rtti : String).length > 10);
 t("ct", () -> [CTypeTools.toString(CFunction([{name: "", opt: false, t: CAbstract("Int", [])}], CAnonymous([]))), CTypeTools.toString(CUnknown), CTypeTools.toString(CDynamic(null)), CTypeTools.toString(CTypedef("a.B", [CEnum("E", [])]))]);
 t("eq", () -> [TypeApi.typeEq(CClass("a", []), CClass("a", [])), TypeApi.typeEq(CClass("a", []), CEnum("a", []))]);
}}
