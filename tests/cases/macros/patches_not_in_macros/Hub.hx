import haxe.macro.Compiler;

class Hub {
	public static function use() {
		Compiler.addGlobalMetadata("Later", "@mark(1)", false, true, false);
		Compiler.addGlobalMetadata("", "@:build(Hub.build())", true, true, false);
		@:privateAccess Compiler.setFieldType("Later", "y", "Null<Int>");
		Compiler.removeField("Later", "gone", true);
	}

	static function build():Array<haxe.macro.Expr.Field>
		return null;
}
