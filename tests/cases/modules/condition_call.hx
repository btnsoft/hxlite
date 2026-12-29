class Main {
	static function main() {
		trace(1);
		#if (js(1) && true)
		trace(2);
		#end
	}
}
