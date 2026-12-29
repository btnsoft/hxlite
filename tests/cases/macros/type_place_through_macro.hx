class Main {
	static macro function show(e)
		return macro $e;
	static function main()
		show((null : Array<
			Array<Nope>>));
}
