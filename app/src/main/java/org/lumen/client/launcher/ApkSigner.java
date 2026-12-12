// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

/** Makes the RSA signature the native patcher asks for. The private key stays on the Java side. */
public interface ApkSigner {
    /** RSASSA-PKCS1-v1_5 with SHA-256 over {@code data}. */
    byte[] sign(byte[] data) throws Exception;
}
