import haxe.macro.Context; import haxe.macro.Type;
extern abstract EA(String) from Dynamic to String { public function new(d:Dynamic); }
extern class EC {} extern enum EE { A; }  abstract NA(Int) { public function f() return 1; }
extern abstract EB(Int) { public inline function f() return 1; }
@:coreType abstract CT {} @:coreType extern abstract CX {}
class Main { static macro function m() { for (n in ["EA", "EC", "EE", "NA", "EB", "CT", "CX"]) { var t = Context.getType(n); var b:BaseType = switch t { case TInst(c, _): c.get(); case TAbstract(c, _): c.get(); case TEnum(c, _): c.get(); case TType(c, _): c.get(); case _: null; }; Sys.println(n + " " + b.isExtern + " " + switch t { case TAbstract(c, _): "impl " + (c.get().impl == null ? "null" : "" + c.get().impl.get().isExtern + " " + [for (f in c.get().impl.get().statics.get()) f.name + f.isExtern]); case _: ""; }); } return macro null; } static function main() m(); }
