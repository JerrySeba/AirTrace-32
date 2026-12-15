# Put the dashboard online with Vercel and Google Sheets

This gives you a public link like `https://airtrace32.vercel.app` that anyone
can open, with every reading saved as a row in a Google Sheet you own.

Why a Google Sheet? Vercel wipes its own disk all the time, so the SQLite
file used on your laptop would lose data. The Sheet keeps the data safe, and
you can open it any time to look at or download the readings.

It takes about 20 minutes and costs nothing. You need a Google account and a
GitHub account (the one that owns the AirTrace-32 repo).

---

## Step 1. Make the Google Sheet

1. Go to https://sheets.new. It opens a new blank spreadsheet.
2. Click "Untitled spreadsheet" at the top left and name it `AirTrace 32 readings`.
3. Look at the address bar. The link looks like this:

   `https://docs.google.com/spreadsheets/d/`**`1AbCdEfGh...XyZ`**`/edit#gid=0`

   The bold part between `/d/` and `/edit` is the **Sheet ID**. Copy it into
   a notepad. You need it in Step 4.

Leave the Sheet empty. The dashboard writes the column names into row 1
the first time a reading arrives.

## Step 2. Make a "robot" Google account for the dashboard

The dashboard can't sign in as you, so you make a service account for it. A
service account is a robot Google user that only gets access to the files you
share with it.

1. Go to https://console.cloud.google.com and sign in with the same Google account.
   Accept the terms if it asks.
2. At the top, click the project picker, then **New project**. Name it
   `airtrace32` and click **Create**. Make sure the new project is selected
   at the top before going on.
3. Turn on the Sheets API: open
   https://console.cloud.google.com/apis/library/sheets.googleapis.com
   and click **Enable**.
4. Make the service account: open
   https://console.cloud.google.com/iam-admin/serviceaccounts and click
   **Create service account**.
   - Name: `airtrace-dashboard`
   - Click **Create and continue**, then **Done**. You don't need to give it any roles.
5. Click the new service account in the list. Copy its **email**. It looks like
   `airtrace-dashboard@airtrace32.iam.gserviceaccount.com`.
6. Open the **Keys** tab, then **Add key**, then **Create new key**, choose **JSON**,
   and click **Create**. A `.json` file downloads.

**Keep that JSON file secret.** It works like a password. Never put it in
the GitHub repo, a chat or a screenshot. If it leaks, delete the key on the
same Keys tab and make a new one.

(If Google says key creation is disabled, your account is managed by a
school or company that blocks it. Use a personal Gmail account instead.)

## Step 3. Share the Sheet with the robot

1. Go back to your `AirTrace 32 readings` Sheet.
2. Click **Share** (top right).
3. Paste the service account email from Step 2.5. Set it to **Editor**.
4. Untick "Notify people" (the robot has no inbox), then click **Share**.

## Step 4. Deploy on Vercel

The dashboard code must be on the repo's `main` branch first, because
Vercel publishes `main`. (Ask Claude to open and merge the pull request.)

1. Go to https://vercel.com/signup and choose **Continue with GitHub**. Pick
   the free **Hobby** plan.
2. Click **Add New…**, then **Project**. Find `AirTrace-32` and click **Import**.
   If it isn't listed, click "Adjust GitHub App Permissions" and give Vercel
   access to that repo.
3. On the setup screen:
   - **Root Directory:** click **Edit** and pick `dashboard`. This one matters.
   - **Framework Preset:** it should say FastAPI. If it says Other, that's fine too.
4. Open **Environment Variables** and add these three:

   | Name | Value |
   | --- | --- |
   | `GOOGLE_SHEET_ID` | The Sheet ID from Step 1 |
   | `GOOGLE_SERVICE_ACCOUNT_JSON` | Open the JSON key file in Notepad, select everything (Ctrl+A), copy and paste it all here |
   | `AIRTRACE_API_KEY` | A password you make up, e.g. `aqi-node-7f3k9q2m`. Devices must send this to save readings, so strangers can't post junk to your map. |

5. Click **Deploy** and wait about a minute.
6. Click the link Vercel shows. Add `/api/health` to the end, for example
   `https://airtrace32.vercel.app/api/health`. You should see
   `"storage":"google_sheets"`.

If something is wrong, the same page (and the top right of the dashboard)
says what to fix. "Share the Sheet with ..." means Step 3 was missed.
"API is disabled" means Step 2.3 was missed. After you change an
environment variable on Vercel, go to **Deployments**, open the ⋯ menu on
the latest one and click **Redeploy**.

## Step 5. Put demo data on the map

On your laptop, in the `dashboard` folder, run:

```bash
python tools/fake_data.py --url https://YOUR-APP.vercel.app --api-key YOUR-API-KEY --hours 6
```

That adds 6 hours of fake walks at Silk Board, KR Puram, Peenya and
Whitefield (about 2,900 rows). Open the dashboard link and you'll see them.
New rows also appear in your Google Sheet.

To keep it moving during a demo, add `--live --interval 10`. Leave the
interval at 10 s or more. Google lets the dashboard do about 60 writes a
minute.

The fake device names start with `sim_`. To remove them before the real
survey, delete those rows in the Sheet (use Data → Create a filter on the
`device_id` column, filter to `sim_`, select the rows, delete).

## Step 6. Connect the ESP32 over Bluetooth

Open your Vercel link in Chrome or Edge on the laptop, click **Connect
Bluetooth** and pick **AirTrace-32**. Each reading the node sends is saved
to the Sheet through the dashboard. If you set `AIRTRACE_API_KEY`, open
**Settings** in the "Live from the node" panel and enter it once (it is kept
in that browser). Full steps, including the Chrome flag needed on Linux, are
in the main README under "Connect the node to the laptop over Bluetooth".

Optional: the node can also upload by itself over Wi-Fi. Put this in
`secrets.h` (see `include/secrets.example.h`):

```
INGEST_URL     "https://YOUR-APP.vercel.app/api/readings"
INGEST_API_KEY "YOUR-API-KEY"
```

## Limits to know

- **Speed:** each dashboard refresh reads the whole Sheet (cached for 10 s).
  That's quick for tens of thousands of rows. Past about 100,000 rows, start a
  new Sheet (or a new tab, set with `GOOGLE_SHEET_TAB`) for each survey phase.
- **Size:** a Google Sheet holds 10 million cells, which is about 700,000 readings.
- **Cold starts:** the first visit after a quiet spell can take a few seconds.
- **Don't edit the header row** or reorder the columns in the Sheet. Adding
  notes in new columns to the right is fine.
