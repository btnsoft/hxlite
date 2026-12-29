class Main {
    static function main() {
        var it = new IntIterator(2, 5);
        var d:Dynamic = it;
        trace(it.hasNext(), it.next(), d.hasNext != null, d.next != null);
        var f = it.next;
        trace(f());
    }
}
