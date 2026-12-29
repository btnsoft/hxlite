import haxe.macro.Context;
import haxe.macro.Expr;
class M {
	static var notes:Array<String> = [];
	static function note(s:String) notes.push(s);
	public static macro function log() return macro $v{notes.join("; ")};
	#if macro
	static function has(p:String) return switch Context.follow(Context.getType(p)) { case TInst(c, _): c.get().meta.has(":src"); default: false; }
	#end
	public static macro function build():Array<Field> {
		var c = Context.getLocalClass().get(), fs = Context.getBuildFields();
		for (f in fs) if (f.name == "SRC") switch f.kind {
			case FVar(_, e):
				c.meta.add(":src", [e], c.pos);
				switch e.expr { case EConst(CString(s)) if (s != ""): note(c.name + " wants " + s + " " + has(s)); default: note(c.name + " built"); }
			default:
		}
		return [for (f in fs) if (f.name != "SRC") f];
	}
}
