package a.b;
import haxe.macro.Context;
class M { static var n = 0; public static macro function m(p:String) { var c = "Zed" + n++; Context.defineType({pack: p == "" ? [] : p.split("."), name: c, pos: Context.currentPos(), params: [], kind: TDClass(), fields: []}); return macro $v{try Std.string(Context.getType(c)) catch (e:Dynamic) "none " + e}; } }
