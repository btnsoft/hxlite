package haxe.macro;

import haxe.macro.Expr;

/* Turns "a $x ${y + 1}" into the sum of its parts, as a String. */
class Format {
	#if macro
	public static function format(estr:Expr):Expr {
		var text = switch estr.expr {
			case EConst(CString(s)): s;
			case _: Context.error("Constant string required", estr.pos);
		}
		var where = Context.getPosInfos(estr.pos), first = where.min + 1, sum:Null<Expr> = null;
		function at(from:Int, to:Int) return Context.makePosition({file: where.file, min: first + from, max: first + to});
		function add(e:Expr, to:Int)
			sum = sum == null ? e : {expr: EBinop(OpAdd, sum, e), pos: Context.makePosition({file: where.file, min: where.min, max: first + to})};
		function plain(from:Int, to:Int) if (to > from || sum == null) add({expr: EConst(CString(text.substring(from, to))), pos: at(from, to)}, to);
		function starts(c:Int) return (c >= 'a'.code && c <= 'z'.code) || (c >= 'A'.code && c <= 'Z'.code) || c == '_'.code;
		var i = 0, from = 0;
		while (i < text.length) {
			if (StringTools.fastCodeAt(text, i++) != "$".code) continue;
			if (i == text.length) {
				plain(from, i - 1);
				from = i - 1;
				break;
			}
			var c = StringTools.fastCodeAt(text, i);
			plain(from, i - 1);         /* every dollar sign ends the part before it */
			from = i - 1;
			if (c == "$".code) from = i++;        /* one of the two stays */
			else if (c == "{".code) {
				var open = 1, k = i + 1;
				while (k < text.length && open > 0) switch StringTools.fastCodeAt(text, k++) {
					case "{".code: open++;
					case "}".code: open--;
				}
				if (open > 0) Context.error("Closing brace not found", at(i, i + 1));
				add(Context.parseInlineString(text.substring(i + 1, k - 1), at(i + 1, k - 1)), k);
				from = i = k;
			} else if (starts(c)) {
				var k = i + 1;
				while (k < text.length && (starts(StringTools.fastCodeAt(text, k)) || (StringTools.fastCodeAt(text, k) >= '0'.code && StringTools.fastCodeAt(text, k) <= '9'.code))) k++;
				add({expr: EConst(CIdent(text.substring(i, k))), pos: at(i, k)}, k);
				from = i = k;
			}
		}
		if (from < text.length || sum == null) plain(from, text.length);
		return {expr: ECheckType(sum, TPath({pack: [], name: "String", params: []})), pos: sum.pos};
	}
	#end
}
