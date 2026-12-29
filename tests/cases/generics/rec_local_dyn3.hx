class Main { static function main() { function loop(t) { if (t != null) loop(t.next); } loop({next:null}); trace(1); } }
