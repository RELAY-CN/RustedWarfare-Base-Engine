"""The comparison gate must fail on bit errors and setup failures."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import compare_reference as runner


class ReferenceRunnerTest(unittest.TestCase):
    def test_signed_zero_failure_includes_reproducer(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'actual.out'
            path.write_text('80000000\n', encoding='utf-8')
            result = runner.compare(path, ['00000000'], ['abs'], ['abs 80000000'],
                                    [{'input_line': 1, 'step': 0}])
            self.assertEqual(1, result['mismatches'])
            failure = json.loads(path.with_suffix('.failures.json').read_text())[0]
            self.assertEqual('abs 80000000', failure['input'])
            self.assertEqual([0], failure['differing_words'])

    def test_truncated_record_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'actual.out'
            path.write_text('00000001\n', encoding='utf-8')
            result = runner.compare(path, ['00000001 00000002'], ['state'], ['input'],
                                    [{'input_line': 1, 'step': 3}])
            self.assertEqual(1, result['mismatches'])
            self.assertEqual([1], result['first_mismatches'][0]['differing_words'])

    def test_missing_lines_fail(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'actual.out'
            path.write_text('', encoding='utf-8')
            with self.assertRaisesRegex(RuntimeError, 'line count'):
                runner.compare(path, ['00000000'], ['abs'], ['input'],
                               [{'input_line': 1, 'step': 0}])

    def test_success_replaces_previous_failures(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'actual.out'
            path.write_text('80000000\n', encoding='utf-8')
            args = (path, ['00000000'], ['abs'], ['abs 00000000'],
                    [{'input_line': 1, 'step': 0}])
            self.assertEqual(1, runner.compare(*args)['mismatches'])
            path.write_text('00000000\n', encoding='utf-8')
            self.assertEqual(0, runner.compare(*args)['mismatches'])
            failures = json.loads(path.with_suffix('.failures.json').read_text())
            self.assertEqual([], failures)

    def test_setup_failure_replaces_previous_pass(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            report = output / 'report.json'
            report.write_text('{"status":"passed"}', encoding='utf-8')
            args = ['compare_reference.py', '--desktop', directory,
                    '--hps-zip', str(output/'missing.zip'), '--asm-jar', str(output/'missing.jar'),
                    '--output', directory, '--samples', '20']
            with patch.object(sys, 'argv', args), self.assertRaises(FileNotFoundError):
                runner.main()
            data = json.loads(report.read_text())
            self.assertEqual('failed', data['status'])
            self.assertIn('FileNotFoundError', data['error'])
            self.assertEqual({}, data['references'])


if __name__ == '__main__':
    unittest.main()
