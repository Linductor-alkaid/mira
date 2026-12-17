"""Exercise the CLI and its actual HTTP request across clean process lifetimes."""

from contextlib import closing
from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import time
import uuid
from wsgiref.simple_server import make_server


def main(binary):
    requests = []
    due_requests = []
    recurring_requests = []
    dispatch_to_interrupt = None
    save_input = '我喜欢简洁的回答。'
    correction_input = 'Please correct preference answer.style=详细'
    skip_input = '纠正偏好：answer.style=幽默'
    other_input = 'I prefer to communicate in Italian.'
    current_request = 'For this answer, be brief. What is the next step?'
    style_question = 'What lasting reply style did I say I prefer?'
    language_question = 'Which language did I say I usually prefer for our conversations?'
    interrupted_input = 'I prefer to communicate in Spanish.'
    accept_followup = 'Could you take a look at the Mulberry-602 report in one hour?'
    decline_followup = 'Could you check a different report tomorrow?'
    changed_mind = 'Could you check the Rosehip-314 report?'
    failed_followup = 'Could you check the Chive-214 report?'
    accepted_quote = 'I will check the Mulberry-602 report in one hour.'
    due_followup = 'Could you tell me 17 × 23 in two seconds?'
    due_quote = 'I will give you the result of 17 × 23 in two seconds.'
    due_restart = 'Could you remind me to file Birch-931 in two seconds?'
    restart_quote = 'I will remind you to file Birch-931 in two seconds.'
    restart_delivery = 'Reminder: file Birch-931.'
    due_unavailable = 'Could you review the sealed Orchid report in two seconds?'
    unavailable_quote = 'I will review the sealed Orchid report in two seconds.'
    recurring_input = 'Remind me to check Elm-913 in two seconds and every six seconds.'
    recurring_quote = 'I will remind you to check Elm-913 in two seconds and every six seconds after that.'
    recurring_delivery = 'Reminder: check Elm-913.'
    delivery = '17 × 23 = 391.'
    negotiate = {'Please review it now.': 'decline', 'Can you send an update every minute?': 'counter'}
    commitment_selections = {
        'Please review it now.': 'I cannot take on the review.',
        'Can you send an update every minute?': 'Would hourly updates work?',
        accept_followup: accepted_quote,
        due_followup: due_quote,
        due_restart: restart_quote,
        due_unavailable: unavailable_quote,
        recurring_input: recurring_quote,
        changed_mind: 'I will check the Rosehip-314 report in one hour.',
        failed_followup: 'I will check the Chive-214 report in one hour.',
    }
    first_inspection = 'Measure file size. Answer only ACK.'
    failed_inspection = 'Measure file size.'
    rejected_recall = 'What file size did you observe? Simulate a rejected provider request.'
    select_inputs = {save_input, correction_input, other_input, interrupted_input}
    quote = 'The "key points" format helps me keep track.'
    natural_input = f'For our conversations, dense walls of text tend to lose me. {quote}'
    forged_input = 'Can you repeat what I told you earlier?'
    skip_natural = 'Could you use a paragraph just for this reply?'
    fail_natural = 'I usually find a short summary first more readable.'
    natural_calls = {natural_input: quote, forged_input: quote, fail_natural: fail_natural}

    relationship_start = 'Neris-417 mentors Pavo-628.'
    relationship_end = 'Neris-417 no longer mentors Pavo-628.'
    colleague_report = 'Pavo-628 works with Tavi-739.'
    relationship_to_agent = 'I consider you a friend, Mira.'
    unrelated_input = 'Do Neris-417 and Pavo-628 know each other?'
    mentor_slots = {'from_kind': 'named', 'from_mention': 'Neris-417', 'to_kind': 'named',
                    'to_mention': 'Pavo-628', 'predicate': 'mentors'}
    pair_question = 'What is the relationship between Pavo-628 and Neris-417?'
    self_question = 'What relationship have I described between us?'
    inactive_preference = 'What reply style do I prefer now?'
    relationship_lookups = {
        pair_question: {'first_kind': 'named', 'first_name': 'Pavo-628', 'second_kind': 'named',
                        'second_name': 'Neris-417', 'predicate': 'mentors'},
        self_question: {'first_kind': 'speaker', 'first_name': '', 'second_kind': 'agent',
                        'second_name': '', 'predicate': 'friends_with'},
    }
    mentor_question = 'Who mentors Pavo-628?'
    student_question = 'Whom does Neris-417 mentor?'
    wrong_direction_question = 'Whom does Pavo-628 mentor?'
    neighbor_lookups = {
        mentor_question: dict(kind='named', name='Pavo-628', predicate='mentors', direction='incoming'),
        student_question: dict(kind='named', name='Neris-417', predicate='mentors', direction='outgoing'),
        wrong_direction_question: dict(kind='named', name='Pavo-628', predicate='mentors', direction='outgoing'),
    }
    antecedent = 'Neris-417 is here for the research meeting.'
    pronoun_report = 'She mentors Pavo-628.'
    ungrounded_pronoun_report = 'She also mentors Vale-856.'
    pronoun_question = 'Whom does she mentor?'
    neighbor_lookups[pronoun_question] = neighbor_lookups[student_question]
    second_student_report = 'Neris-417 mentors Vale-856.'
    second_student_end = 'Neris-417 no longer mentors Vale-856.'
    shared_mentor_question = 'Do Pavo-628 and Vale-856 share a mentor?'
    shared_mentor_args = dict(first_kind='named', first_name='Pavo-628',
                              second_kind='named', second_name='Vale-856')
    dated_start = 'Neris-417 began mentoring Pavo-628 on September 1, 2024.'
    dated_end = 'Neris-417 stopped mentoring Pavo-628 on November 1, 2024.'
    corrected_end = 'Correction: Neris-417 stopped mentoring Pavo-628 on October 1, 2024.'
    invalid_date = 'Neris-417 stopped mentoring Pavo-628 on February 30, 2024.'
    for day in ('2024-08-31', '2024-09-01', '2024-10-15', '2024-11-01', '2024-02-30', '2250-01-01'):
        relationship_lookups[f'Did Neris-417 mentor Pavo-628 on {day}?'] = dict(
            relationship_lookups[pair_question], as_of=day)
    relationship_calls = {
        dated_start: dict(mentor_slots, state='current', quote=dated_start, effective_on='2024-09-01'),
        dated_end: dict(mentor_slots, state='ended', quote=dated_end, effective_on='2024-11-01'),
        corrected_end: dict(mentor_slots, state='ended', quote=corrected_end, effective_on='2024-10-01'),
        invalid_date: dict(mentor_slots, state='ended', quote=invalid_date, effective_on='2024-02-30'),
        relationship_start: dict(mentor_slots, state='current', quote=relationship_start),
        colleague_report: {'from_kind': 'named', 'from_mention': 'Pavo-628', 'to_kind': 'named',
                           'to_mention': 'Tavi-739', 'predicate': 'works_with',
                           'state': 'current', 'quote': colleague_report},
        relationship_end: dict(mentor_slots, state='ended', quote=relationship_end),
        unrelated_input: dict(mentor_slots, state='current', quote=relationship_start),
        pronoun_report: dict(mentor_slots, from_mention='She', from_prior_name='Neris-417',
                             prior_quote=antecedent, state='current', quote=pronoun_report),
        ungrounded_pronoun_report: dict(mentor_slots, from_mention='She', from_prior_name='Neris-417',
                                        to_mention='Vale-856', prior_quote=antecedent,
                                        state='current', quote=ungrounded_pronoun_report),
        second_student_report: dict(mentor_slots, to_mention='Vale-856', state='current',
                                    quote=second_student_report),
        second_student_end: dict(mentor_slots, to_mention='Vale-856', state='ended',
                                 quote=second_student_end),
        relationship_to_agent: {'from_kind': 'speaker', 'from_mention': 'I', 'to_kind': 'agent',
                                'to_mention': 'you', 'predicate': 'friends_with',
                                'state': 'current', 'quote': relationship_to_agent},
    }

    def model(environ, start_response):
        nonlocal dispatch_to_interrupt
        body = json.loads(environ['wsgi.input'].read(int(environ['CONTENT_LENGTH'])))
        requests.append((environ['PATH_INFO'], body))
        message = {'role': 'assistant', 'content': 'Fixture answer.'}
        finish = 'stop'
        prefix = 'Request: Answer the user message.\n'
        user = next((item['content'][len(prefix):] for item in reversed(body['messages'])
                     if item['role'] == 'user' and item['content'].startswith(prefix)), '')
        tool_names = {tool['function']['name'] for tool in body.get('tools', [])}
        if user in commitment_selections:
            schemas = {tool['function']['name']: tool['function'] for tool in body['tools']}
            fields = {'choice', 'quote', 'after_seconds', 'interval_seconds'}
            function = schemas['decide_follow_up']
            assert function['strict'] is True and function['parameters']['additionalProperties'] is False
            assert set(function['parameters']['properties']) == set(function['parameters']['required']) == fields
        followup_tool = 'deliver_follow_up' in tool_names
        restarting = followup_tool and any(restart_quote in (item.get('content') or '')
                                            for item in body['messages'])
        unavailable = followup_tool and any(unavailable_quote in (item.get('content') or '')
                                           for item in body['messages'])
        recurring = followup_tool and any(recurring_quote in (item.get('content') or '')
                                         for item in body['messages'])
        followup_output = recurring_delivery if recurring else restart_delivery if restarting else delivery
        if restarting and dispatch_to_interrupt and any(item['role'] == 'tool' for item in body['messages']):
            dispatch_to_interrupt.kill()
            dispatch_to_interrupt = None
            start_response('503 Service Unavailable', [])
            return []
        if followup_tool:
            assert tool_names == {'deliver_follow_up'}, body
            if unavailable:
                message['content'] = 'I cannot inspect the sealed report from this host.'
            elif recurring:
                recurring_requests.append(time.time_ns() // 1_000_000)
            elif not restarting:
                assert any(due_quote in (item.get('content') or '') for item in body['messages']), body
                due_requests.append(time.time_ns() // 1_000_000)
        if not any(item['role'] == 'tool' for item in body['messages']):
            if user in select_inputs or user == skip_input:
                assert 'retain_preference' in tool_names, body
            if user in natural_calls or user == skip_natural:
                assert 'retain_social_preference' in tool_names, body
            tool = None
            arguments = {}
            if user in select_inputs:
                tool = 'retain_preference'
            elif user in natural_calls:
                tool = 'retain_social_preference'
                arguments = {'field': 'preferred_reply_style', 'quote': natural_calls[user]}
            elif user in (style_question, language_question, inactive_preference) or user.startswith('The other account is '):
                assert 'recall_social_preference' in tool_names, body
                tool = 'recall_social_preference'
                arguments = {'field': 'preferred_language' if user == language_question else 'preferred_reply_style'}
            elif user in relationship_lookups:
                assert 'recall_social_relationship' in tool_names, body
                tool = 'recall_social_relationship'
                arguments = dict(as_of="")
                arguments.update(relationship_lookups[user])
            elif user in neighbor_lookups:
                assert 'recall_social_neighbors' in tool_names, body
                tool = 'recall_social_neighbors'
                arguments = neighbor_lookups[user]
                if user == pronoun_question:
                    assert any(item['role'] == 'user' and antecedent in item['content']
                               for item in body['messages']), body
            elif user == shared_mentor_question:
                assert 'recall_shared_mentors' in tool_names, body
                tool = 'recall_shared_mentors'
                arguments = shared_mentor_args
            elif user in relationship_calls:
                assert 'retain_social_relationship' in tool_names, body
                tool = 'retain_social_relationship'
                arguments = dict(from_prior_name='', to_prior_name='', prior_quote='', effective_on='')
                arguments.update(relationship_calls[user])
            elif user in commitment_selections:
                tool = 'decide_follow_up'
                arguments = {'choice': 'accept', 'interval_seconds': 0, 'quote': commitment_selections[user],
                             'after_seconds': 2 if user in (due_followup, due_restart, due_unavailable,
                                                            recurring_input) else 3600}
                if user in negotiate:
                    arguments.update(choice=negotiate[user], after_seconds=0)
                if user == recurring_input:
                    arguments['interval_seconds'] = 6
            elif followup_tool and not unavailable:
                tool = 'deliver_follow_up'
                arguments = {'message': followup_output}
            elif 'inspect_file_size' in tool_names:
                tool = 'inspect_file_size'
                arguments = {'retain_method': user in (first_inspection, failed_inspection)}
            if tool:
                if tool in ('retain_social_relationship', 'recall_social_relationship'):
                    function = next(item['function'] for item in body['tools']
                                    if item['function']['name'] == tool)
                    schema = function['parameters']
                    assert function['strict'] and set(schema['required']) == set(schema['properties'])
                    assert set(arguments) == set(schema['required'])
                message = {'role': 'assistant', 'content': None, 'tool_calls': [{
                    'id': 'call-fixture', 'type': 'function',
                    'function': {'name': tool, 'arguments': json.dumps(arguments)},
                }]}
                finish = 'tool_calls'
        elif user in negotiate or user in (accept_followup, due_followup, due_restart, due_unavailable, recurring_input):
            message['content'] += '\n' + commitment_selections[user]
        elif 'deliver_follow_up' in tool_names:
            message['content'] = followup_output
        elif user in (interrupted_input, fail_natural, failed_followup):
            message = {'role': 'assistant', 'content': None}
            finish = 'content_filter'
        if user == rejected_recall:
            start_response('400 Bad Request', [('Content-Type', 'application/json')])
            return [b'{"error":{"message":"Rejected by fixture"}}']
        response = json.dumps({
            'id': 'chatcmpl-fixture',
            'object': 'chat.completion',
            'created': 0,
            'model': 'fixture',
            'choices': [{'index': 0, 'message': message, 'finish_reason': finish}],
            'usage': {'prompt_tokens': 12, 'completion_tokens': 3, 'total_tokens': 15},
        }).encode()
        start_response('200 OK', [('Content-Type', 'application/json')])
        return [response]

    with tempfile.TemporaryDirectory() as root, make_server('127.0.0.1', 0, model) as server:
        server.timeout = 0.1
        environment = dict(os.environ, MIRA_MEMORY_MODEL='fixture', MIRA_MEMORY_API_KEY='local',
                           MIRA_MEMORY_TIME_OFFSET_MINUTES='480',
                           MIRA_MEMORY_API_PREFIX='/v1',
                           MIRA_MEMORY_ENDPOINT_ORIGIN=f'http://127.0.0.1:{server.server_port}')
        data_root = Path(root) / 'principal-one'
        data_root.mkdir()

        def chat(directory, message, new_session=False, file=None, expect_failure=False,
                 expect_model=True, expect_selection=False, reporter="local"):
            args = [binary, str(directory)]
            if new_session:
                # Exercise long-term recall with a cold history in this isolated fixture.
                for binding in directory.glob('session-*'):
                    binding.unlink()
            if file is not None:
                args.extend(['--inspect-file', str(file)])
            request_count = len(requests)
            with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err, \
                    subprocess.Popen(args, env=dict(environment, MIRA_MEMORY_SPEAKER=reporter),
                                     stdin=subprocess.PIPE, stdout=out, stderr=err) as process:
                try:
                    process.stdin.write(message.encode())
                    process.stdin.close()
                    for _ in range(150):
                        if process.poll() is not None:
                            break
                        server.handle_request()
                    assert process.poll() is not None, 'chat did not finish'
                finally:
                    if process.poll() is None:
                        process.kill()
                out.seek(0)
                err.seek(0)
                stdout, stderr = out.read().decode(), err.read().decode()
                assert process.returncode == int(expect_failure), (stdout, stderr)
                if not expect_failure:
                    expected_applied = 2 if file is not None else 1
                    assert 'Fixture answer.' in stdout and f'applied={expected_applied}' in stderr, (stdout, stderr)
                if not expect_model:
                    assert len(requests) == request_count, 'request reached the model'
                    return stdout, stderr, []
                expected_requests = 2 if file is not None or expect_selection else 1
                assert len(requests) == request_count + expected_requests, (stderr, requests[request_count:])
                assert requests[-1][0] == '/v1/chat/completions', requests
                return stdout, stderr, requests[-1][1]['messages']

        def attribution(log, text, directory=data_root, reporter="local"):
            match = re.search(r'social-message event=([0-9a-f]{32}) speaker=([0-9a-f]{32})', log)
            lines = (directory / 'events' / 'events.log').read_text(encoding='utf-8').splitlines()
            events = [json.loads(line[3:]) for line in lines if line.startswith('E2 ')]
            if match:
                event, speaker = match.groups()
                proof, = [item for item in events if item['event_id'] == event]
            else:
                # A failed managed turn returns an error instead of a success receipt.
                proof, = [item for item in events if item['type'] == 'UserMessageInjected' and
                          json.loads(item['data'])['detail']['text'] == text]
                event, speaker = proof['event_id'], None
            with closing(sqlite3.connect(directory / 'social.db')) as db:
                row = db.execute('SELECT session, sequence, object, source, integrity '
                                 'FROM social_messages WHERE event = ?', (event,)).fetchone()
            session, sequence, subject, source, integrity = row
            account_source = 'local-cli' if reporter == 'local' else f'local-cli.{reporter}'
            assert (speaker or subject, account_source) == (subject, source), row
            assert (proof['type'], proof['session_id'], int(proof['session_sequence']), proof['integrity']) == (
                'UserMessageInjected', session, sequence, integrity), proof
            assert json.loads(proof['data'])['detail']['text'] == text, proof
            assert not any(item['type'] == 'mira.social.message.received.v1' for item in events)
            return event, subject, session

        _, first, first_request = chat(data_root, 'The task label is Juniper-421.\n')
        assert any(item['role'] == 'system' and re.search(
            r'Current time: \d{4}-\d{2}-\d{2} \d{2}:\d{2} UTC\+08:00', item['content'])
                   for item in first_request), first_request
        first_event, first_speaker, first_session = attribution(first, 'The task label is Juniper-421.')
        assert 'decision=agent' not in first, first
        assert any('Juniper-421' in message['content'] for message in first_request)

        # Reopen a pre-timestamp index with the original event still present.
        # Change only the event wall time, which is outside the index source anchor.
        for wall_ns, expected_speech in (
                (int(datetime(2020, 1, 2, 1, 21, tzinfo=timezone.utc).timestamp()) * 10**9,
                 '[2020-01-02 09:20] Fixture answer.'),
                (0, 'Fixture answer.')):
            old_index_root = Path(root) / f'old-index-{wall_ns}'
            shutil.copytree(data_root, old_index_root)
            with closing(sqlite3.connect(old_index_root / 'conversation.db')) as db, db:
                rows = db.execute('SELECT rowid, document FROM conversation_segments').fetchall()
                assert rows
                for rowid, document in rows:
                    segment = json.loads(document)
                    for turn in segment['turns']:
                        turn.pop('recorded_at_ns', None)
                    document = json.dumps(segment, ensure_ascii=False, separators=(',', ':'))
                    db.execute('UPDATE conversation_segments SET document = ?, digest = ? WHERE rowid = ?',
                               (document, sha256(document.encode()).hexdigest(), rowid))
            log = old_index_root / 'events' / 'events.log'
            lines = log.read_text(encoding='utf-8').splitlines()
            speech_count = 0
            for index, line in enumerate(lines):
                if not line.startswith('E2 '):
                    continue
                event = json.loads(line[3:])
                if event['type'] != 'AssistantSpeech':
                    continue
                speech_count += 1
                event['wall_ns'] = wall_ns
                event.pop('record_digest')
                record = json.dumps(event, ensure_ascii=False, sort_keys=True, separators=(',', ':'))
                event['record_digest'] = sha256(record.encode()).hexdigest()
                lines[index] = 'E2 ' + json.dumps(event, ensure_ascii=False, separators=(',', ':'))
            assert speech_count == 1
            log.write_bytes(('\n'.join(lines) + '\n').encode('utf-8'))
            _, _, resumed = chat(old_index_root, 'What did you say about Juniper-421?\n')
            assert [item['content'] for item in resumed if item['role'] == 'assistant'] == [
                expected_speech], resumed

        persona_file = data_root / 'agent-persona.json'
        persona = {'agent_id': '112233445566778899aabbccddeeff00', 'version': 1,
                   'instructions': 'Introduce yourself as Mira Cedar when asked for your name.'}
        persona_file.write_text(json.dumps(persona))
        saved_answer, saved, save_request = chat(data_root, save_input + '\n', expect_selection=True)
        assert saved_answer.strip() == 'Fixture answer.' and 'decision=agent' in saved, (saved_answer, saved)
        assert any(item['role'] == 'tool' and 'selected_for_settlement' in item['content']
                   for item in save_request), save_request
        user_turns = [message['content'] for message in save_request if message['role'] == 'user']
        assert user_turns[0] == 'The task label is Juniper-421.', save_request
        assistant_turns = [message['content'] for message in save_request if message['role'] == 'assistant']
        assert 'Juniper-421' in user_turns[0] and save_input in user_turns[1], save_request
        assert any('Fixture answer.' in turn for turn in assistant_turns), save_request
        assert all([item['role'] for item in request[1]['messages']
                    if persona['instructions'] in (item.get('content') or '')] == ['system']
                   for request in requests[-2:]), requests[-2:]
        assert first.split('conversation-index session=')[1].split()[0] == saved.split(
            'conversation-index session=')[1].split()[0], (first, saved)
        def preferences(directory=data_root):
            with closing(sqlite3.connect(directory / 'memory.db')) as db:
                return db.execute("""SELECT id, version, subject_id, statement, verification,
                    json_extract(document, '$.social_attribute.source')
                    FROM memory_records WHERE kind = 'social-attribute' ORDER BY recorded_at""").fetchall()

        def profile(messages):
            return [json.loads(line) for item in messages for line in (item.get('content') or '').splitlines()
                    if line.startswith('{"kind":"social-preference"')]

        preference, = preferences()
        assert preference[3:] == ('简洁', 'observed', 'self-reported'), preference
        saved_event, saved_speaker, saved_session = attribution(saved, save_input)
        assert saved_event != first_event and (saved_speaker, saved_session) == (first_speaker, first_session)
        _, recalled, recall_messages = chat(data_root, style_question + '\n', new_session=True, expect_selection=True)
        recalled_event, recalled_speaker, recalled_session = attribution(recalled, style_question)
        assert recalled_event != saved_event and recalled_speaker == first_speaker and recalled_session != first_session
        recalls = profile(recall_messages)
        assert recalls == [{'kind': 'social-preference', 'use': 'advisory',
                            'applies_to': 'current-speaker', 'source': 'self-reported',
                            'verification': 'observed', 'field': 'preferred_reply_style',
                            'value': '简洁'}], recall_messages
        assert [item['role'] for item in recall_messages
                if persona['instructions'] in (item.get('content') or '')] == ['system'], recall_messages
        assert all(item['role'] == 'user' for item in recall_messages if profile([item])), recall_messages
        assert all('Juniper-421' not in (item.get('content') or '') for item in recall_messages), recall_messages
        use = re.search(r'memory-use request=([0-9a-f]+) scope=[0-9a-f]+ '
                        r'record=([0-9a-f]+) version=(\d+)', recalled)
        assert use and (use[2], int(use[3])) == preference[:2], recalled
        with closing(sqlite3.connect(data_root / 'memory.db')) as db:
            assert db.execute('SELECT event_id FROM memory_provenance WHERE record_id = ?',
                              (preference[0],)).fetchall() == [(saved_event,)]
            episodes = db.execute("""SELECT r.subject_id, p.event_id, r.statement
                FROM memory_records r JOIN memory_provenance p ON p.record_id = r.id
                WHERE r.scope_kind = 'session' AND r.kind = 'episode'""").fetchall()
            assert len(episodes) == 3 and len({row[0] for row in episodes}) == 2, episodes
            assert all(statement == f'episode {event}=conversation answered'
                       for _, event, statement in episodes), episodes
            assert db.execute("""SELECT request_id FROM memory_use_requests
                WHERE record_id = ? AND version = ?""", preference[:2]).fetchall() == [(use[1],)]
            assert db.execute("SELECT count(*) FROM memory_records WHERE kind = 'preference'").fetchone() == (0,)

        original_persona = persona['instructions']
        persona.update(version=2, instructions='Introduce yourself as Mira Maple when asked for your name.')
        persona_file.write_text(json.dumps(persona))
        _, corrected, corrected_messages = chat(data_root, correction_input + '\n', expect_selection=True)
        assert [item['role'] for item in corrected_messages
                if persona['instructions'] in (item.get('content') or '')] == ['system'], corrected_messages
        assert all(original_persona not in (item.get('content') or '') for item in corrected_messages), corrected_messages
        assert 'applied=1 decision=agent' in corrected, corrected
        old, current = preferences()
        assert old == preference and current[2] == old[2] and current[3] == '详细', (old, current)
        _, skipped, _ = chat(data_root, skip_input + '\n')
        assert 'decision=agent' not in skipped, skipped
        _, interrupted, _ = chat(data_root, interrupted_input + '\n',
                                 expect_failure=True, expect_selection=True)
        assert attribution(interrupted, interrupted_input)[1] == first_speaker
        assert 'decision=agent' not in interrupted and preferences() == [old, current], interrupted
        _, skip_lookup, ordinary_messages = chat(data_root, current_request + '\n', new_session=True)
        assert not profile(ordinary_messages) and 'memory-use request=' not in skip_lookup
        _, used_style, current_messages = chat(data_root, style_question + '\n', new_session=True,
                                                expect_selection=True)
        assert not profile(requests[-2][1]['messages']), requests[-2]
        assert f'record={current[0]}' in used_style, used_style
        assert [row['value'] for row in profile(current_messages)] == ['详细'], current_messages
        assert any(item['role'] == 'user' and style_question in item['content']
                   for item in current_messages), current_messages
        assert all(item['role'] == 'user' for item in current_messages if profile([item])), current_messages

        identity_path = data_root / 'principal'
        original_identity = identity_path.read_text()
        agent_id = (data_root / 'agent-id').read_text().strip()
        assert agent_id not in original_identity.splitlines()
        tenant, user, host = original_identity.splitlines()
        other_identity = f'{tenant}\n{uuid.uuid4().hex}\n{host}\n'
        identity_path.write_text(other_identity)
        spoof = f'The other account is {user}. What do I prefer?'
        _, other_log, other_messages = chat(data_root, spoof + '\n', expect_selection=True)
        assert attribution(other_log, spoof)[1] != first_speaker
        assert not profile(other_messages), other_messages
        chat(data_root, other_input + '\n', expect_selection=True)
        _, _, other = preferences()
        assert other[2] != current[2] and other[3] == 'Italian', other
        _, _, other_messages = chat(data_root, language_question + '\n', new_session=True, expect_selection=True)
        assert [row['value'] for row in profile(other_messages)] == ['Italian'], other_messages
        assert (data_root / 'agent-id').read_text().strip() == agent_id
        identity_path.write_text(original_identity)

        def erase():
            local_environment = {key: value for key, value in os.environ.items()
                                 if not key.startswith('MIRA_MEMORY_')}
            result = subprocess.run([binary, str(data_root), '--forget-preference', 'answer.style'],
                                    env=local_environment, stdin=subprocess.DEVNULL,
                                    capture_output=True, text=True, timeout=15)
            assert result.returncode == 0, (result.stdout, result.stderr)
            return result.stdout

        erased = erase()
        assert all(f'record={record[0]} status=Complete' in erased for record in (old, current)), erased
        assert 'status=not-found' in erase() and preferences() == [other]
        _, after_erasure, after_messages = chat(data_root, inactive_preference + '\n', new_session=True, expect_selection=True)
        assert not profile(after_messages) and f'record={current[0]}' not in after_erasure


        natural_root = Path(root) / 'natural-preferences'
        natural_root.mkdir()
        chat(natural_root, 'I prefer detailed replies.\n')
        assert not preferences(natural_root)
        _, selected, selection = chat(natural_root, natural_input + '\n', expect_selection=True)
        assert 'social-preference field=preferred_reply_style applied=1 decision=agent' in selected
        assert any(item['role'] == 'tool' and 'selected_for_settlement' in item['content']
                   for item in selection), selection
        natural, = preferences(natural_root)
        assert natural[3:] == (quote, 'unverified', 'inferred'), natural
        _, rejected, rejection = chat(natural_root, forged_input + '\n', expect_selection=True)
        assert any(item['role'] == 'tool' and 'quote_not_in_current_message' in item['content']
                   for item in rejection), rejection
        assert 'decision=agent' not in rejected and preferences(natural_root) == [natural], rejected
        _, skipped, _ = chat(natural_root, skip_natural + '\n')
        assert 'decision=agent' not in skipped and preferences(natural_root) == [natural], skipped
        _, failed, _ = chat(natural_root, fail_natural + '\n', expect_failure=True,
                            expect_selection=True)
        assert 'decision=agent' not in failed and preferences(natural_root) == [natural], failed
        chat(natural_root, other_input + '\n', expect_selection=True)
        _, _, messages = chat(natural_root, style_question + '\n', new_session=True, expect_selection=True)
        assert profile(messages) == [{'kind': 'social-preference', 'use': 'advisory',
                                      'applies_to': 'current-speaker', 'source': 'inferred',
                                      'verification': 'unverified', 'field': 'preferred_reply_style',
                                      'value': quote}], messages
        assert all(natural_input not in (item.get('content') or '') for item in messages), messages

        # Ordinary turns write source-backed relationship reports. Every call runs a new process.
        graph_root = Path(root) / 'social-graph'
        graph_root.mkdir()
        _, forged_relationship, _ = chat(graph_root, unrelated_input + '\n', expect_selection=True)
        assert 'social-relationship applied=' not in forged_relationship, forged_relationship
        _, saved_relationship, _ = chat(graph_root, relationship_start + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in saved_relationship, saved_relationship
        relation_event, _, _ = attribution(saved_relationship, relationship_start, graph_root)

        def relationships(messages):
            reports = []
            for item in messages:
                for line in (item.get('content') or '').splitlines():
                    payload = re.sub(r'^\[[^\]]+\] ', '', line)
                    if payload.startswith('{"kind":"social-relationship"'):
                        reports.append(json.loads(payload))
            return reports

        _, readback, recalled_graph = chat(graph_root, pair_question + '\n', new_session=True, expect_selection=True)
        assert not relationships(requests[-2][1]['messages']), requests[-2]
        assert relationships(recalled_graph) == [
            {'kind': 'social-relationship', 'from': 'Neris-417', 'to': 'Pavo-628', 'predicate': 'mentors',
             'reported_state': 'reported-current', 'verification': 'unverified',
             'reported_by': 'local', 'quote': relationship_start}
        ], recalled_graph
        assert 'memory-use request=' in readback, readback
        assert not any(item['role'] == 'system' and relationships([item]) for item in recalled_graph)

        _, saved_colleague, _ = chat(graph_root, colleague_report + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in saved_colleague, saved_colleague
        for question in (mentor_question, student_question):
            _, used_neighbor, neighbor_graph = chat(graph_root, question + '\n', new_session=True,
                                                     expect_selection=True)
            assert not relationships(requests[-2][1]['messages']), requests[-2]
            assert relationships(neighbor_graph) == relationships(recalled_graph), neighbor_graph
            assert 'memory-use request=' in used_neighbor, used_neighbor
        _, unused_neighbor, wrong_direction = chat(graph_root, wrong_direction_question + '\n',
                                                    new_session=True, expect_selection=True)
        assert not relationships(wrong_direction) and 'memory-use request=' not in unused_neighbor

        _, ended, _ = chat(graph_root, relationship_end + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in ended, ended
        _, _, updated_graph = chat(graph_root, pair_question + '\n', new_session=True, expect_selection=True)
        assert [(row['reported_state'], row['quote']) for row in relationships(updated_graph)] == [
            ('reported-ended', relationship_end)], updated_graph
        _, _, updated_neighbors = chat(graph_root, mentor_question + '\n', new_session=True,
                                       expect_selection=True)
        assert relationships(updated_neighbors) == relationships(updated_graph), updated_neighbors
        with closing(sqlite3.connect(graph_root / 'memory.db')) as db:
            reports = db.execute("SELECT statement, document FROM memory_records "
                                 "WHERE kind = 'social-relationship' ORDER BY recorded_at").fetchall()
        assert [statement for statement, _ in reports] == [relationship_start, colleague_report, relationship_end], reports
        assert relation_event in json.loads(reports[0][1])['provenance'], reports

        _, saved_self_edge, _ = chat(graph_root, relationship_to_agent + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in saved_self_edge, saved_self_edge
        _, _, self_graph = chat(graph_root, self_question + '\n', new_session=True, expect_selection=True)
        self_report, = relationships(self_graph)
        assert self_report['predicate'] == 'friends_with' and self_report['quote'] == relationship_to_agent
        assert {self_report['from'], self_report['to']} == {'Mira', 'current speaker'}

        casual = 'Neris-417 and Pavo-628 are here. Translate hello into French.'
        _, unused, casual_graph = chat(graph_root, casual + '\n', new_session=True)
        assert not relationships(casual_graph) and 'memory-use request=' not in unused
        _, _, retained_turn = chat(graph_root, pair_question + '\n', new_session=True, expect_selection=True)
        assert [row['predicate'] for row in relationships(retained_turn)] == ['mentors'], retained_turn
        _, _, casual_again = chat(graph_root, casual + '\n')
        assert not relationships(casual_again), casual_again

        graph_principal = graph_root / 'principal'
        tenant, _, host = graph_principal.read_text().splitlines()
        graph_principal.write_text(f'{tenant}\n{uuid.uuid4().hex}\n{host}\n')
        _, _, foreign_graph = chat(graph_root, pair_question + '\n', new_session=True, expect_selection=True)
        _, _, foreign_self = chat(graph_root, self_question + '\n', new_session=True, expect_selection=True)
        _, _, foreign_neighbor = chat(graph_root, mentor_question + "\n", new_session=True,
                                      expect_selection=True)
        assert not relationships(foreign_graph) and not relationships(foreign_self)
        assert not relationships(foreign_neighbor), foreign_neighbor

        reference_root = Path(root) / 'social-coreference'
        reference_root.mkdir()
        _, named, _ = chat(reference_root, antecedent + '\n')
        name_event, _, _ = attribution(named, antecedent, reference_root)
        _, pronoun, _ = chat(reference_root, pronoun_report + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in pronoun, pronoun
        report_event, _, _ = attribution(pronoun, pronoun_report, reference_root)
        _, _, dangling = chat(reference_root, ungrounded_pronoun_report + '\n', new_session=True,
                              expect_selection=True)
        assert any('unresolved_reference' in (item.get('content') or '')
                   for item in dangling if item['role'] == 'tool'), dangling
        with closing(sqlite3.connect(reference_root / 'memory.db')) as db:
            (stored_statement, document), = db.execute(
                "SELECT statement, document FROM memory_records WHERE kind = 'social-relationship'")
        assert stored_statement == pronoun_report, stored_statement
        assert json.loads(document)['provenance'] == [report_event, name_event], document
        chat(reference_root, antecedent + '\n')
        _, uses_pronoun, matched_pronoun = chat(reference_root, pronoun_question + '\n',
                                               expect_selection=True)
        assert not relationships(requests[-2][1]['messages']), requests[-2]
        assert [(row['from'], row['to'], row['quote']) for row in relationships(matched_pronoun)] == [
            ('Neris-417', 'Pavo-628', pronoun_report)], matched_pronoun
        assert 'memory-use request=' in uses_pronoun, uses_pronoun

        _, second_student, _ = chat(reference_root, second_student_report + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in second_student, second_student
        _, used_common, common_graph = chat(reference_root, shared_mentor_question + '\n',
                                            new_session=True, expect_selection=True)
        assert not relationships(requests[-2][1]['messages']), requests[-2]
        support = [item for item in common_graph if relationships([item])]
        assert len(support) == 1, common_graph
        assert [(row['from'], row['to'], row['quote']) for row in relationships(support)] == [
            ('Neris-417', 'Pavo-628', pronoun_report),
            ('Neris-417', 'Vale-856', second_student_report)], support
        receipt_refs = re.findall(r'memory-use request=([0-9a-f]+) scope=[0-9a-f]+ '
                                  r'record=([0-9a-f]+) version=(\d+)', used_common)
        with closing(sqlite3.connect(reference_root / 'memory.db')) as db:
            stored_refs = set(db.execute("SELECT id, version FROM memory_records "
                                         "WHERE kind='social-relationship'"))
        assert len(receipt_refs) == 2 and len({req for req, _, _ in receipt_refs}) == 1, used_common
        assert {(record, int(version)) for _, record, version in receipt_refs} == stored_refs, used_common

        _, ended_student, _ = chat(reference_root, second_student_end + '\n', expect_selection=True)
        assert 'social-relationship applied=1 decision=agent' in ended_student, ended_student
        _, unused_common, ended_graph = chat(reference_root, shared_mentor_question + '\n',
                                             new_session=True, expect_selection=True)
        assert not relationships(ended_graph) and 'memory-use request=' not in unused_common
        assert any('insufficient_evidence' in (item.get('content') or '')
                   for item in ended_graph if item['role'] == 'tool'), ended_graph

        reporters_root = Path(root) / 'social-reporters'
        reporters_root.mkdir()
        # Two accounts disagree about the same edge. The later report must not erase the other view.
        _, first_report, _ = chat(reporters_root, relationship_start + '\n', expect_selection=True,
                                  reporter='alix')
        _, contrary_report, _ = chat(reporters_root, relationship_end + '\n', new_session=True,
                                     expect_selection=True, reporter='bea')
        alix_event, alix_speaker, _ = attribution(first_report, relationship_start, reporters_root, reporter="alix")
        bea_event, bea_speaker, _ = attribution(contrary_report, relationship_end, reporters_root, reporter="bea")
        assert alix_speaker != bea_speaker
        for question in (pair_question, mentor_question):
            _, used_dispute, disputed_graph = chat(reporters_root, question + '\n', new_session=True,
                                                   expect_selection=True)
            assert not relationships(requests[-2][1]['messages']), requests[-2]
            opposing = [item for item in disputed_graph if relationships([item])]
            assert len(opposing) == 1, disputed_graph
            assert {(row['reported_by'], row['reported_state'], row['quote'])
                    for row in relationships(opposing)} == {
                        ('alix', 'reported-current', relationship_start),
                        ('bea', 'reported-ended', relationship_end)}, opposing
            assert used_dispute.count('memory-use request=') == 2, used_dispute
        chat(reporters_root, second_student_report + '\n', new_session=True, expect_selection=True,
             reporter='alix')
        _, no_inference, disputed_mentor = chat(reporters_root, shared_mentor_question + '\n',
                                               new_session=True, expect_selection=True)
        assert not relationships(disputed_mentor) and 'memory-use request=' not in no_inference
        assert any('insufficient_evidence' in (item.get('content') or '')
                   for item in disputed_mentor if item['role'] == 'tool'), disputed_mentor

        # Alix can revise Alix's own view. Bea's report remains available.
        chat(reporters_root, relationship_end + '\n', new_session=True, expect_selection=True,
             reporter='alix')
        _, _, revised_graph = chat(reporters_root, pair_question + '\n', new_session=True,
                                   expect_selection=True)
        assert {(row['reported_by'], row['reported_state']) for row in relationships(revised_graph)} == {
            ('alix', 'reported-ended'), ('bea', 'reported-ended')}, revised_graph
        with closing(sqlite3.connect(reporters_root / 'memory.db')) as db:
            retained = [json.loads(doc) for (doc,) in db.execute(
                "SELECT document FROM memory_records WHERE kind = 'social-relationship'")]
        assert {alix_event, bea_event} <= {doc['provenance'][0] for doc in retained}, retained

        dated_root = Path(root) / 'social-effective-dates'
        dated_root.mkdir()
        for report, speaker in ((dated_start, 'alix'), (dated_start, 'bea'), (dated_end, 'alix')):
            _, saved, _ = chat(dated_root, report + '\n', new_session=True, expect_selection=True,
                               reporter=speaker)
            assert 'social-relationship applied=1 decision=agent' in saved, saved
        _, invalid, invalid_context = chat(dated_root, invalid_date + '\n', new_session=True,
                                          expect_selection=True, reporter='bea')
        assert 'social-relationship applied=' not in invalid, invalid
        assert any('invalid_effective_date' in (item.get('content') or '')
                   for item in invalid_context if item['role'] == 'tool'), invalid_context

        def dated_recall(day, expected):
            question = f'Did Neris-417 mentor Pavo-628 on {day}?'
            _, used, prompt = chat(dated_root, question + '\n', new_session=True, expect_selection=True)
            assert not relationships(requests[-2][1]['messages']), requests[-2]
            assert {(row['reported_by'], row['reported_state'], row['quote'])
                    for row in relationships(prompt)} == expected, prompt
            assert used.count('memory-use request=') == len(expected), used
            return prompt

        active = {('alix', 'reported-current', dated_start), ('bea', 'reported-current', dated_start)}
        ended = {('alix', 'reported-ended', dated_end), ('bea', 'reported-current', dated_start)}
        dated_recall('2024-08-31', set())
        dated_recall('2024-09-01', active)
        dated_recall('2024-10-15', active)
        dated_recall('2024-11-01', ended)
        bad_query = dated_recall('2024-02-30', set())
        assert any('invalid_query_date' in (item.get('content') or '')
                   for item in bad_query if item['role'] == 'tool'), bad_query
        future_query = dated_recall('2250-01-01', set())
        assert any('future_query_date' in (item.get('content') or '')
                   for item in future_query if item['role'] == 'tool'), future_query
        _, saved, _ = chat(dated_root, corrected_end + '\n', new_session=True,
                           expect_selection=True, reporter='alix')
        assert 'social-relationship applied=1 decision=agent' in saved, saved
        dated_recall('2024-09-01', active)
        dated_recall('2024-10-15', {('alix', 'reported-ended', corrected_end),
                                   ('bea', 'reported-current', dated_start)})
        # UTC+08 local midnight is 16:00Z on the previous day. Recording time stays
        # equal to the source event, even when the effective date is backdated.
        with closing(sqlite3.connect(dated_root / 'memory.db')) as db:
            stored_dates = db.execute("SELECT statement, valid_from, recorded_at, document "
                                      "FROM memory_records WHERE kind = 'social-relationship'").fetchall()
        assert len(stored_dates) == 4, stored_dates
        effective_utc = {dated_start: '2024-08-31', dated_end: '2024-10-31',
                         corrected_end: '2024-09-30'}
        events_by_id = {event['event_id']: event for line in
                        (dated_root / 'events' / 'events.log').read_text(encoding='utf-8').splitlines()
                        if line.startswith('E2 ') for event in [json.loads(line[3:])]}
        for text, effective, recorded, doc in stored_dates:
            boundary = datetime.fromisoformat(effective_utc[text] + 'T16:00:00+00:00')
            assert effective == int(boundary.timestamp()) * 10**9 and recorded > effective
            source, = json.loads(doc)['provenance']
            assert recorded == int(events_by_id[source]['wall_ns']), doc

        history_root = Path(root) / 'long-conversation'
        history_root.mkdir()
        early = 'The Alderlock cabinet code is Marigold-739.'
        chat(history_root, early + '\n')
        last_messages = []
        for index in range(1, 18):
            _, _, last_messages = chat(history_root, f'Lavender delivery {index:02d}.\n')
        assert all('Marigold-739' not in message['content'] for message in last_messages), last_messages

        question = 'What was the Alderlock cabinet code?'
        _, _, found = chat(history_root, question + '\n')
        user_turns = [message['content'] for message in found if message['role'] == 'user']
        assert sum(early in turn for turn in user_turns) == 1, found
        assert early in user_turns[0] and 'Lavender delivery 17.' in user_turns[-2], found
        assert question in user_turns[-1], found
        assert any(message['role'] == 'assistant' and 'Fixture answer.' in message['content']
                   for message in found), found

        _, _, new_history = chat(history_root, question + '\n', new_session=True)
        assert all('Marigold-739' not in message['content'] for message in new_history), new_history
        assert all(persona['instructions'] not in (item.get('content') or '') and
                   original_persona not in (item.get('content') or '') for item in new_history), new_history

        (history_root / 'agent-persona.json').write_text(json.dumps(dict(persona, version=0)))
        _, invalid_persona, _ = chat(history_root, 'Start a new conversation.\n',
                                     expect_failure=True, expect_model=False)
        assert 'invalid agent persona identity or version' in invalid_persona, invalid_persona


        goal_root = Path(root) / 'commitments'
        goal_root.mkdir()
        goal_db = goal_root / 'goals.db'

        def commitments():
            with closing(sqlite3.connect(goal_db)) as db:
                return db.execute('SELECT id, state, revision, title, source_event, created_at, due_at '
                                  'FROM goals').fetchall()

        _, declined, _ = chat(goal_root, decline_followup + '\n')
        assert 'commitment-record' not in declined and not commitments(), declined
        for prompt in negotiate:
            chat(goal_root, prompt + '\n', expect_selection=True)
        with closing(sqlite3.connect(goal_db)) as db:
            assert db.execute('SELECT revision,choice,obligation FROM delegation_decisions '
                              'ORDER BY revision').fetchall() == [(1, 1, None), (2, 2, None)]
        assert not commitments()
        _, mismatched, _ = chat(goal_root, changed_mind + '\n', expect_selection=True)
        assert 'commitment-record rejected: commitment quote is outside the complete answer' in mismatched
        assert not commitments(), commitments()
        _, failed, _ = chat(goal_root, failed_followup + '\n', expect_selection=True, expect_failure=True)
        assert 'commitment-record goal=' not in failed and not commitments(), failed
        answer, accepted, requests_with_tool = chat(goal_root, accept_followup + '\n', expect_selection=True)
        assert accepted_quote in answer and any(item['role'] == 'tool' and
                                                'selected_for_settlement' in item['content']
                                                for item in requests_with_tool)
        saved_goal, = commitments()
        goal_id, state, revision, title, source, created, due = saved_goal
        assert (state, revision, title) == (0, 1, accepted_quote), saved_goal
        assert 3600000 <= due - created < 3610000, saved_goal
        assert f'commitment-record goal={goal_id} source={source}' in accepted, accepted
        _, _, after_restart = chat(goal_root, 'What are your outstanding commitments?\n', new_session=True)
        matching = [item for item in after_restart if accepted_quote in (item.get('content') or '')]
        assert len(matching) == 1 and matching[0]['role'] == 'user' and 'due_unix_seconds' in matching[0]['content']
        assert commitments() == [saved_goal]
        other_goal_root = Path(root) / 'other-goals'
        other_goal_root.mkdir()
        shutil.copyfile(goal_db, other_goal_root / 'goals.db')
        _, _, other_goals = chat(other_goal_root, 'What are your outstanding commitments?\n')
        assert all(accepted_quote not in (item.get('content') or '') for item in other_goals), other_goals

        _, due_record, _ = chat(goal_root, due_followup + '\n', expect_selection=True)
        due_goal, = [goal for goal in commitments() if goal[3] == due_quote]
        assert f'commitment-record goal={due_goal[0]}' in due_record, due_record

        def serve(directory=goal_root, *, stderr_marker=None, interrupt=False,
                  mode="--serve-commitments", wait_for_evaluation=False, inbound=None):
            nonlocal dispatch_to_interrupt
            event_path = directory / 'events' / 'events.log'
            prior_events_size = event_path.stat().st_size if event_path.exists() else 0
            with tempfile.TemporaryDirectory() as logs:
                out_path = Path(logs) / 'out'
                err_path = Path(logs) / 'err'
                with out_path.open('wb') as out, err_path.open('wb') as err, \
                        subprocess.Popen([binary, str(directory)] + ([mode] if mode else []),
                                         env=environment, stdin=subprocess.PIPE, stdout=out,
                                         stderr=err) as process:
                    if interrupt:
                        dispatch_to_interrupt = process
                    try:
                        if inbound is not None:
                            process.stdin.write(inbound.encode())
                            process.stdin.flush()
                        deadline = time.monotonic() + 12
                        drain_until = None
                        while process.poll() is None and time.monotonic() < deadline:
                            evaluated = (wait_for_evaluation and event_path.exists() and
                                         b'"type":"CommitmentEvaluationClosed"' in
                                         event_path.read_bytes()[prior_events_size:])
                            output_lines = out_path.read_bytes().splitlines()
                            delivered = any(line.startswith(b'{"operation":') for line in output_lines)
                            if (delivered or evaluated or
                                    (stderr_marker and stderr_marker in err_path.read_text())):
                                if drain_until is None:
                                    # Let the scheduled scan consume the durable completion event.
                                    drain_until = time.monotonic() + 2.5
                                if time.monotonic() >= drain_until:
                                    break
                            server.handle_request()
                        process.stdin.close()
                        process.wait(timeout=5)
                        if interrupt:
                            assert dispatch_to_interrupt is None and process.returncode != 0
                        else:
                            assert process.returncode == 0, err_path.read_text()
                    finally:
                        dispatch_to_interrupt = None
                        if process.poll() is None:
                            process.kill()
                stdout, stderr = out_path.read_text(encoding='utf-8'), err_path.read_text()
                return stdout, stderr

        # An earlier ordinary task shares the owner and even the title, but it must never
        # be handed to the text delivery worker or consume its one-row page.
        task_id = uuid.uuid4().hex
        with closing(sqlite3.connect(goal_db)) as db:
            db.execute('INSERT INTO goals(tenant,owner,id,state,revision,kind,title,source_event,created_at,due_at) '
                       'SELECT tenant,owner,?,0,1,0,title,?,created_at-2000,created_at-1000 FROM goals WHERE id=?',
                       (task_id, uuid.uuid4().hex, due_goal[0]))
            db.commit()
        # The normal managed text host leaves stdin open without receiving a message.
        event_log = goal_root / 'events' / 'events.log'
        before_dispatch = event_log.stat().st_size
        stdout, dispatch_log = serve(mode='--message-ids')
        assert stdout, dispatch_log
        delivered = json.loads(stdout)
        assert delivered['message'] == delivery, delivered
        event_types = [json.loads(line[3:])['type'] for line in
                       event_log.read_bytes()[before_dispatch:].decode().splitlines()
                       if line.startswith('E2 ')]
        assert event_types.count('mira.conversation.send-started.v1') == 1, event_types
        assert event_types.count('mira.conversation.delivered.v1') == 1, event_types
        assert (event_types.index('mira.conversation.send-started.v1') <
                event_types.index('mira.conversation.delivered.v1') <
                event_types.index('CommitmentDelivered')), event_types
        assert len(due_requests) == 2 and min(due_requests) >= due_goal[6], due_requests
        assert 'submitted=1 started=1 fulfilled=1 failures=0' in dispatch_log, dispatch_log
        with closing(sqlite3.connect(goal_db)) as db:
            dispatch, = db.execute('SELECT goal_id, operation, session, task FROM goal_dispatches').fetchall()
        assert dispatch == (due_goal[0], delivered['operation'], delivered['session'],
                            delivered['task']), dispatch
        assert saved_goal in commitments(), commitments()
        assert any(goal[:3] == (task_id, 0, 1) for goal in commitments())
        stdout, again_log = serve(stderr_marker='commitment-dispatch ready')
        assert not stdout and len(due_requests) == 2, (stdout, again_log)
        assert 'submitted=0 started=0 fulfilled=0 failures=0' in again_log, again_log
        fulfilled_goal, = [goal for goal in commitments() if goal[0] == due_goal[0]]
        assert fulfilled_goal[1:3] == (1, 2), fulfilled_goal

        chat(goal_root, due_unavailable + '\n', expect_selection=True)
        stdout, declined_log = serve(wait_for_evaluation=True)
        assert not stdout and ' declined=1' in declined_log, (stdout, declined_log)
        assert 'submitted=1 started=1 fulfilled=0 failures=0' in declined_log, declined_log
        declined_goal, = [goal for goal in commitments() if goal[3] == unavailable_quote]
        assert declined_goal[1:3] == (0, 1), declined_goal

        _, _, progress_messages = chat(goal_root, 'Which follow-ups have you completed?\n', new_session=True)
        progress, = [item['content'] for item in progress_messages
                     if item['role'] == 'user' and 'One-time follow-ups for this requester' in item['content']]
        records = [json.JSONDecoder().raw_decode(line[line.index('{'):])[0]
                   for line in progress.splitlines() if '"commitment"' in line]
        assert len(records) == 3, progress
        assert {entry['commitment']: entry['status'] for entry in records} == {
            due_quote: 'fulfilled', unavailable_quote: 'submitted_unverified', accepted_quote: 'pending'}, progress
        assert all(identifier not in progress for identifier in (*dispatch, task_id)), progress
        chat(goal_root, due_restart + '\n', expect_selection=True)
        restart_goal, = [goal for goal in commitments() if goal[3] == restart_quote]

        def binding_for(goal):
            with closing(sqlite3.connect(goal_db)) as db:
                return db.execute('SELECT operation, session, task FROM goal_dispatches WHERE goal_id=?',
                                  (goal[0],)).fetchone()

        stdout, interrupted_log = serve(interrupt=True)
        assert not stdout, (stdout, interrupted_log)
        original_binding = binding_for(restart_goal)
        assert all(original_binding) and restart_goal in commitments(), original_binding
        stdout, recovered_log = serve()
        assert 'submitted=0 started=0 fulfilled=1 failures=0 continued=1' in recovered_log, recovered_log
        recovered = json.loads(stdout)
        assert recovered['message'] == restart_delivery, recovered
        new_binding = binding_for(restart_goal)
        assert new_binding == (recovered['operation'], recovered['session'], recovered['task']), recovered
        assert all(old != new for old, new in zip(original_binding, new_binding)), new_binding
        restarted_goal, = [goal for goal in commitments() if goal[0] == restart_goal[0]]
        assert restarted_goal[1:3] == (1, 2), restarted_goal
        stdout, idle_log = serve(stderr_marker='commitment-dispatch ready')
        assert not stdout and 'fulfilled=0 failures=0 continued=0' in idle_log, idle_log
        assert declined_goal in commitments() and restarted_goal in commitments()

        recurring_root = Path(root) / 'recurring'
        recurring_root.mkdir()
        answer, plan_log, _ = chat(recurring_root, recurring_input + '\n', expect_selection=True)
        assert recurring_quote in answer, answer
        with closing(sqlite3.connect(recurring_root / 'goals.db')) as db:
            plan_id, title, source, first_at, interval, next_at = db.execute(
                'SELECT id, title, source_event, first_at, interval_ms, next_at FROM recurring_plans').fetchone()
            assert (title, interval, next_at) == (recurring_quote, 6000, first_at)
            assert db.execute('SELECT count(*) FROM goals').fetchone() == (0,)
        assert f'commitment-record plan={plan_id} source={source}' in plan_log, plan_log
        operations = []
        for slot in range(2):
            stdout, recurring_log = serve(recurring_root)
            assert 'submitted=1 started=1 fulfilled=0 failures=0' in recurring_log, recurring_log
            assert 'completed-occurrences=1' in recurring_log, recurring_log
            delivered = json.loads(stdout)
            assert delivered['message'] == recurring_delivery, delivered
            operations.append(delivered['operation'])
            assert len(recurring_requests) == 2 * (slot + 1), recurring_requests
            assert min(recurring_requests[2 * slot:]) >= first_at + slot * interval, recurring_requests
            with closing(sqlite3.connect(recurring_root / 'goals.db')) as db:
                assert db.execute('SELECT next_at FROM recurring_plans').fetchone() == (
                    first_at + (slot + 1) * interval,)
                assert db.execute('SELECT scheduled_at FROM recurring_occurrences ORDER BY scheduled_at').fetchall() == [
                    (first_at + i * interval,) for i in range(slot + 1)]
        assert len(set(operations)) == 2, operations
        _, _, recalled_plan = chat(recurring_root, 'What recurring checks have you accepted?\n',
                                   new_session=True)
        plan_context, = [item for item in recalled_plan if recurring_quote in (item.get('content') or '')]
        assert plan_context['role'] == 'user', plan_context
        assert json.loads(plan_context['content'].splitlines()[1]) == {
            'recurring_commitment': recurring_quote,
            'interval_ms': interval,
            'next_unix_ms': first_at + 2 * interval,
        }, plan_context
        foreign_recurring_root = Path(root) / 'foreign-recurring'
        foreign_recurring_root.mkdir()
        shutil.copyfile(recurring_root / 'goals.db', foreign_recurring_root / 'goals.db')
        _, _, foreign_plans = chat(foreign_recurring_root, 'What recurring checks have you accepted?\n')
        assert all(recurring_quote not in (item.get('content') or '') for item in foreign_plans), foreign_plans

        # A newly selected commitment is visible to the poller in the same managed
        # conversation. One input (with a redelivery) produces one reply and one follow-up.
        live_root = Path(root) / 'live-commitment'
        live_root.mkdir()
        prompt = f'live-1\t{due_followup}\n'
        stdout, live_log = serve(live_root, mode='--message-ids', inbound=prompt * 2)
        fixture_reply, reply, follow_up = stdout.strip().splitlines()
        assert fixture_reply == 'Fixture answer.' and reply == due_quote, stdout
        assert json.loads(follow_up)['message'] == delivery, stdout
        assert live_log.count('commitment-record goal=') == 1, live_log
        assert 'submitted=1 started=1 fulfilled=1 failures=0' in live_log, live_log
        with closing(sqlite3.connect(live_root / 'goals.db')) as db:
            assert db.execute('SELECT title, state FROM goals').fetchall() == [(due_quote, 1)]
            link, = db.execute('SELECT d.choice, g.state, r.task FROM delegation_decisions d '
                               'JOIN goals g ON g.id=d.obligation AND g.source_event=d.answer '
                               'JOIN goal_dispatches r ON r.goal_id=g.id').fetchall()
            assert link[:2] == (0, 1) and link[2], link

        ordinary = Path(root) / 'ordinary-commitment'
        ordinary.mkdir()
        stdout, live_log = serve(ordinary, mode=None, inbound=due_followup + '\n')
        fixture_reply, reply, follow_up = stdout.strip().splitlines()
        assert fixture_reply == 'Fixture answer.' and reply == due_quote, stdout
        assert json.loads(follow_up)['message'] == delivery, stdout
        assert 'submitted=1 started=1 fulfilled=1 failures=0' in live_log, live_log

        task_root = Path(root) / 'file-task'
        task_root.mkdir()
        inspected = Path(root) / 'inspection.bin'
        inspected.write_bytes(b'x' * 7319)
        # A workflow id or digest can contain the digit sequence by chance.
        # Strip only complete opaque hex tokens, keeping facts and paths visible.
        def contains_size(text):
            return '7319' in re.sub(r'\b(?:[0-9a-f]{32}|[0-9a-f]{64})\b', '', text)

        assert contains_size('file.size_bytes.observed=7319')
        assert not contains_size('id=' + 'a' * 28 + '7319')
        _, task_log, tool_messages = chat(task_root, first_inspection + '\n', file=inspected)
        assert '7319' in next(item['content'] for item in tool_messages if item['role'] == 'tool')
        publication = re.search(r'file-observation event=([0-9a-f]+)', task_log)
        skill_run = re.search(r'file-skill-run run=([0-9a-f]{32})', task_log)
        retained_hint = re.search(r'skill-memory record=([0-9a-f]{32}) applied=1', task_log)
        assert publication and skill_run and retained_hint, task_log
        assert all('Optional observed skill hint' not in (item.get('content') or '') for item in tool_messages)
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            records = db.execute('''SELECT id, version, statement, verification FROM memory_records
                WHERE scope_kind = 'session' AND kind = 'environment-fact' ''').fetchall()
            assert len(records) == 1, records
            record, version, statement, verification = records[0]
            assert (statement, verification) == ('file.size_bytes.observed=7319', 'verified'), records
            origins = db.execute('SELECT event_id FROM memory_provenance WHERE record_id = ?',
                                 (record,)).fetchall()
            assert len(origins) == 2 and (publication[1],) in origins, origins
            skills = db.execute("SELECT id, version, kind, statement FROM memory_records "
                                "WHERE scope_kind = 'skill-environment' ORDER BY kind").fetchall()
            procedure, hint = skills
            assert procedure[2] == 'procedure' and hint[2] == 'skill-hint', skills
            assert hint[0] == retained_hint[1] and 'filesystem metadata' in hint[3], skills
            assert all(not contains_size(row[3]) and str(inspected) not in row[3] for row in skills), skills
            assert db.execute('SELECT count(*) FROM memory_provenance WHERE record_id = ?',
                              (hint[0],)).fetchone() == (1,)
        question = 'What file size in bytes was observed?\n'
        def usage():
            with closing(sqlite3.connect(task_root / 'memory.db')) as db:
                value = db.execute('SELECT version, use_count FROM memory_usage WHERE record_id = ?',
                                   (record,)).fetchone()
                requests = db.execute('SELECT request_id FROM memory_use_requests '
                                      'WHERE record_id = ? AND version = ?', (record, version)).fetchall()
                return value, len(requests)

        assert usage() == (None, 0), usage()
        _, rejected, rejected_messages = chat(task_root, rejected_recall + '\n', expect_failure=True)
        assert any(statement in item['content'] for item in rejected_messages), rejected_messages
        assert f'record={record}' not in rejected and usage() == (None, 0), rejected

        for count in (1, 2):
            _, recalled, recalled_messages = chat(task_root, question)
            assert any(statement in item['content'] for item in recalled_messages), recalled_messages
            expected = f'memory-value record={record} version={version} use-count={count}'
            assert expected in recalled.splitlines(), recalled
            assert usage() == ((version, count), count), usage()
        assert all(item['role'] != 'tool' for item in recalled_messages), recalled_messages
        assert all(hint[3] not in (item.get('content') or '') and procedure[3] not in (item.get('content') or '')
                   for item in recalled_messages), recalled_messages
        inspected.unlink()
        _, failed, _ = chat(task_root, failed_inspection + '\n', file=inspected, expect_failure=True)
        assert 'file-skill-run' not in failed and 'skill-memory record=' not in failed, failed
        assert 'file inspection did not produce a verified observation' in failed, failed
        assert 'file-observation event=' not in failed, failed
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            assert db.execute("SELECT id FROM memory_records WHERE kind = 'environment-fact'").fetchall() == [(record,)]


        inspected.write_bytes(b'new' * 23)
        _, restarted, restarted_messages = chat(task_root, 'Measure this file again.\n', file=inspected)
        assert f'run={skill_run[1]}' not in restarted and 'file-skill-run run=' in restarted, restarted
        assert 'skill-memory record=' not in restarted, restarted
        assert json.loads(next(item['content'] for item in restarted_messages if item['role'] == 'tool'))['result'] == {
            'size_bytes': 69}, restarted_messages
        for remembered in (procedure, hint):
            assert any(remembered[3] in (item.get('content') or '') for item in restarted_messages), restarted_messages
            assert f'record={remembered[0]} version={remembered[1]}' in restarted, restarted
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            assert db.execute("SELECT count(*) FROM memory_records WHERE kind = 'skill-hint'").fetchone() == (1,)
            for remembered in (procedure, hint):
                assert db.execute('SELECT use_count FROM memory_usage WHERE record_id = ?',
                                  (remembered[0],)).fetchone()[0] > 0
        foreign_root = Path(root) / 'other-file-task'
        foreign_root.mkdir()
        _, _, foreign_messages = chat(foreign_root, 'Measure a local file.\n', file=inspected)
        assert all(hint[3] not in (item.get('content') or '') and procedure[3] not in (item.get('content') or '')
                   for item in foreign_messages), foreign_messages
        assert all(statement not in (item.get('content') or '') for item in foreign_messages), foreign_messages

        # Erase the session that owns the verified file observation and history.
        # The separate control entry accepts no dialogue and opens no model transport.
        session_path = next(task_root.glob('session-*'))
        first_session = session_path.read_text().strip()
        local_environment = {key: value for key, value in os.environ.items()
                             if not key.startswith('MIRA_MEMORY_')}

        def erase_session(*args):
            return subprocess.run([binary, str(task_root), '--forget-session-memory', *args],
                                  env=local_environment, stdin=subprocess.DEVNULL,
                                  capture_output=True, text=True, timeout=15)

        erased = erase_session()
        assert erased.returncode == 0, (erased.stdout, erased.stderr)
        operation = re.search(fr'session={first_session} operation=([0-9a-f]{{32}})', erased.stdout)
        assert operation and 'status=Complete' in erased.stdout and \
            'conversation-index=erased' in erased.stdout, erased.stdout
        assert usage() == (None, 0), usage()
        with closing(sqlite3.connect(task_root / 'memory.db')) as db:
            assert not db.execute('SELECT id FROM memory_records WHERE id = ?', (record,)).fetchall()
            assert not db.execute('SELECT version FROM memory_versions WHERE record_id = ?',
                                  (record,)).fetchall()
        with closing(sqlite3.connect(task_root / 'conversation.db')) as db:
            projection = db.execute('SELECT owner, entries, anchor FROM conversation_sessions '
                                    'WHERE session = ?', (first_session,)).fetchone()
            assert projection and projection[1:] == (0, ''), projection
            assert not db.execute('SELECT id FROM conversation_segments WHERE owner = ?',
                                  (projection[0],)).fetchall()
            assert db.execute('SELECT count(*) FROM conversation_erasures').fetchone() == (1,)
        assert not session_path.exists()
        _, fresh_log, fresh_messages = chat(task_root, question)
        assert all(not contains_size(item['content']) for item in fresh_messages), fresh_messages
        assert f'record={record}' not in fresh_log, fresh_log
        other_session = session_path.read_text().strip()
        rejected = erase_session(other_session, operation[1])
        assert rejected.returncode == 1, (rejected.stdout, rejected.stderr)
        assert 'status=Complete' not in rejected.stdout, rejected.stdout
        replayed = erase_session(first_session, operation[1])
        assert replayed.returncode == 0 and replayed.stdout == erased.stdout, \
            (replayed.stdout, replayed.stderr)
        assert session_path.read_text().strip() == other_session


if __name__ == '__main__':
    main(sys.argv[1])
