class Main { static function main() { static var t = new haxe.Template("::foreach names:: hello ::__current__:: ::end::"); trace(t.execute({names:["w"]})); } }
