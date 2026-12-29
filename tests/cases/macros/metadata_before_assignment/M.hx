import haxe.macro.Context;
import haxe.macro.Expr;

class M {
	/* What the metadata covers, for an operator behind the operand and one further away. */
	public static macro function groups():Expr {
		var lines = [];
		for (op in ["=", "+=", ">>=", ">>>=", "??=", "=>", "==", ">=", ">>", "is", "? c :"]) {
			for (code in ['@m a $op B', '@m a + x $op B', '@m a[i + 1] - f(x, y == 2, [z]) * 4 $op B', 'x + @m a $op B'])
				lines.push(code + "   " + text(Context.parseInlineString(code, Context.currentPos())));
		}
		return macro $v{lines};
	}

	#if macro
	static function text(e:Expr):String
		return switch e.expr {
			case EMeta(m, e): "@(" + text(e) + ")";
			case EBinop(_, a, b): "[" + text(a) + " . " + text(b) + "]";
			case ETernary(a, b, c): "[" + text(a) + " ? " + text(b) + " : " + text(c) + "]";
			case EIs(a, _): "[" + text(a) + " is]";
			case _: new haxe.macro.Printer().printExpr(e);
		}
	#end
}
