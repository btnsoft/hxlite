/** Hi
 * there **/
@z @:keep @:rtti class A { @a @b(1) var x = 1; public static final sf = 2; final nf:Int; @:nodoc var hid = 1; public function new(@q y:Int, z = 2) { nf = 1; } @c public inline function d(p = 1) return p;
  static function __init__() {} }
@:rtti abstract class Ab { abstract function f():Int; function n():{var a:Int; function m(x:Int):Void;} return null; static var e1 = [for (i in 0...3) i]; static var e2 = if (true) 1 else 2; static var e3 = { var a = 1; a; };
 static var e4 = (x:Int) -> x * 2; static var e5 = "a".length > 1 ? !true : false; static var e6 = cast(1, Float); static var e7 = (1 : Float); static var e8 = switch 1 { case 1 | 2: "x"; case v if (v > 3): "y"; default: "z"; };
 static var e9 = function(?a:Int, b:String = "x"):Array<Int> { return [a]; }; static var f1 = ~/ab+/gi; static var f2 = 0xFF; static function f3u() {} public static var f3:Void->Int = () -> a.b(1, null)[0]; static function __init__() {} static var a = {b: function(x:Int, y:Null<Int>) return [x]}; static var f4 = 'x${1 + 1}y'; static var f5 = "l\n\t\\é";
 static var f6 = try 1 catch (e:Dynamic) 2; static var f7 = "s" is String; static var f8 = -(3) + ~1; static var f9 = 1...3; static var g1 = 5i64; static var g2 = "1" + { a: 1 }.a; static var g3:Map<String, Array<Int>> = new haxe.ds.StringMap(); static var g4 = A.sf; }
@:rtti class Main extends Base<Int> implements J<String> { public var acc(get, never):Int; function get_acc() return 1; override public function h() {} public function j(a:String) {} var ov:haxe.Constraints.Function; var fl:haxe.extern.EitherType<Int, String>; var ds:haxe.DynamicAccess<Int>; var nn:Null<Null<Int>>; var arf:Array<Int->Void>; var unk = []; public function new() super();
 static function gen<T:{a:Int}>(x:T, y:Array<T>) {} static function rec(o:{?p:Int, q:Rec}) {}
 static function main() { @:privateAccess for (c in ([A, Ab, Main, Base, J] : Array<Dynamic>)) Sys.println(c.__rtti); for (c in ([A, Ab] : Array<Dynamic>)) Sys.println(Reflect.fields(c)); Sys.println(haxe.rtti.Rtti.hasRtti(Base)); Sys.println(haxe.rtti.Rtti.hasRtti(Main));
  var r = haxe.rtti.Rtti.getRtti(Main); Sys.println(r.superClass); for (f in r.fields) Sys.println(f.name + " " + haxe.rtti.CType.CTypeTools.toString(f.type) + " " + f.get + f.set + f.line + f.meta + f.params + f.isOverride + f.isPublic + f.isFinal + f.expr + f.doc); Sys.println(r.meta); try haxe.rtti.Rtti.getRtti(Base) catch (e:String) Sys.println(e);
  Sys.println(haxe.rtti.Rtti.getRtti(A)); } }
typedef Rec = { var r:Rec; }
class Base<T> { function new() {} public function h() {} }
interface J<T> { function j(a:T):Void; }
