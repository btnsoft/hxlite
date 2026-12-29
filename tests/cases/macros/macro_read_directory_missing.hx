class Main {
	static macro function list()
		return macro $v{sys.FileSystem.readDirectory("missing").length};
	static function main()
		trace(list());
}
