class Main {
	static macro function patch() {
		haxe.macro.Compiler.removeField("Data", "gone");
		haxe.macro.Compiler.setFieldType("Data", "x", "String");
		haxe.macro.Compiler.setFieldType("Data", "f", "Bool");
		haxe.macro.Compiler.setFieldType("Data", "$a", "Float");
		switch haxe.macro.Context.getType("Data") {
			case TInst(c, _):
				var l = [for (f in c.get().fields.get()) f.name + ":" + haxe.macro.TypeTools.toString(f.type)];
				return macro $v{l.join(" ")};
			case _:
				return macro null;
		}
	}
	static function main() trace(patch());
}
