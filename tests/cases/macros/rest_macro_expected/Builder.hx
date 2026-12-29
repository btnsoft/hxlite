import haxe.macro.Context;
import haxe.macro.Expr;

class Builder {
	public static macro function keep():Array<Field> return Context.getBuildFields();
}
