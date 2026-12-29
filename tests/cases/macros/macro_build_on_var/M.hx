import haxe.macro.Context;
import haxe.macro.Expr;
class M {
 static var n:Int = 0;
 public static macro function build():Array<Field> { n++; return Context.getBuildFields(); }
 public static macro function read():Expr { return macro $v{n}; }
}
