class Main {
	static function main() {
		Sys.println(M.metas({
			@:one var a = @:two(3) 4;
			@three a++;
			@:four("x") {
				a;
			}
		}));
	}
}
