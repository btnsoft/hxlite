import q.Other;

// A call of a constructor means the enum that is expected, also when another one of that name is imported.
class Main {
	static function show(k:p.Kind)
		trace(k);

	static function main() {
		show(Kind.Var(1));
		show(Kind.Both(2));
		var list:Array<p.Kind> = [Kind.Var(3)];
		trace(list, Std.isOfType(Kind.Both(4), q.Other.Kind));
	}
}
