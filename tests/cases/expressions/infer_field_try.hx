class Main { static function main() { function loop(type) { type.args.field; loop((try type.args catch (e:Dynamic) null)); } trace(1); } }
