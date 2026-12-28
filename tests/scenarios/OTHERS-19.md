# OTHERS-19 The settings of a Convex project, with a key only where it belongs

**Steps.** Read the `.env.local` of a project made with `npx convex dev`, one whose key belongs to another deployment, and one with a backend of its own.

**Expected.** One connection each, with the Cloud URL, the name of the project and its label from the deployment. The key comes along only when it names the same deployment.

**Why it exists.** The settings name a deployment twice, once for HTTP actions, and often hold a production key beside a development address.

**Checked by.** `app/others_tests.blood`
