class Main {
	static function main() {
		#if eval
		trace("first");
		#elseif (haxe == 1)
		trace("never");
		#end
		#if (eval || haxe == 1) trace("decided"); #end
		#if (foo && version("x") > "1.0.0") trace("no"); #else trace("not asked"); #end
		#if foo #if (haxe == 1) #end #if (bar(1) + 2) #end #end
		#if (0x10 == 16 && haxe4) trace("hex"); #end
	}
}
