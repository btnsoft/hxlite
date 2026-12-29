class Main {
	static function unused(f:Void->Int = function() return 1) {}
	static function main() trace("should not run");
}
