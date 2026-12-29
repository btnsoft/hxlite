enum E { A; B(x:Int, ?y:String); }
class Main { static function t(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e) "EXC " + e.message);
static function main() {
 t(() -> Reflect.fields(Date.fromTime(0))); t(() -> Reflect.fields(new StringBuf())); t(() -> Reflect.fields(new haxe.io.BytesBuffer())); t(() -> Reflect.fields(haxe.io.Bytes.alloc(1)));
 t(() -> { var f:Dynamic = Reflect.field(E, "B"); [f(4, "z"), f(5, null)]; }); t(() -> Reflect.field(E, "A")); t(() -> Reflect.isFunction(Reflect.field(E, "B"))); t(() -> Reflect.callMethod(null, Reflect.field(E, "B"), [1, "q"]));
 t(() -> Type.createEnum(E, "B", [1])); t(() -> Type.createEnumIndex(E, 1, [1, "s"])); t(() -> Type.enumEq(Type.createEnum(E, "B", [1]), B(1)));
 t(() -> Type.createEmptyInstance(String) == ""); t(() -> Type.createEmptyInstance(Array)); t(() -> { var a = [1]; a[-1] = 2; 0; });
} }
